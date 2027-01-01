#include "common/mono_trace.h"
#include "common/mono_wait.h"
#include "common/mono_view.h"
#include <bit>
// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/settings.h"
#include "common/mono_settings.h"
#include "core/core.h"
#include <chrono>
#include "core/frontend/emu_window.h"
#include "core/frontend/mono_oot.h"
#include "core/frontend/mono_sun.h"
#include "core/frontend/mono_profile.h"
#include "core/frontend/mono_presentation.h"
#include "core/frontend/mono_capture.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "core/hle/service/hid/hid.h"
#include "core/tracer/recorder.h"
#include "video_core/debug_utils/debug_utils.h"
#include "video_core/pica/pica_core.h"
#include "video_core/renderer_base.h"
#ifdef ANDROID
#include "core/frontend/paired_display.h"
#endif

namespace VideoCore {

static Frontend::EmuWindow& PresentationWindow(Frontend::EmuWindow& main,
                                               Frontend::EmuWindow* secondary) {
#ifdef ANDROID
    if (secondary && Frontend::paired_display && !Frontend::force_dual)
        return *secondary;
#else
    (void)secondary;
#endif
    return main;
}

RendererBase::RendererBase(Core::System& system_, Frontend::EmuWindow& window,
                           Frontend::EmuWindow* secondary_window_)
    : system{system_}, render_window{window}, secondary_window{secondary_window_} {
    MonoInput::touching = false;
    MonoInput::cancel_move = false;
    MonoInput::observed = MonoInput::Wait::Unknown;
    // A state load can reuse a window that still has a visible panel.
    if (window.GetFramebufferLayout().bottom_overlay) {
        window.TouchReleased();
        UpdateCurrentFramebufferLayout(false);
    }
}

RendererBase::~RendererBase() = default;

u32 RendererBase::GetResolutionScaleFactor() {
    const auto graphics_api = Settings::GetWorkingGraphicsAPI();
    if (graphics_api == Settings::GraphicsAPI::Software) {
        // Software renderer always render at native resolution
        return 1;
    }

    const u32 scale_factor = Settings::values.resolution_factor.GetValue();
    return scale_factor != 0 ? scale_factor
                             : PresentationWindow(render_window, secondary_window).GetFramebufferLayout().GetScalingRatio();
}

u8 RendererBase::GetSampleCount() const {
    return Settings::GetAntiAliasingSampleCount(Settings::values.antialiasing.GetValue());
}

void RendererBase::UpdateCurrentFramebufferLayout(bool is_portrait_mode) {
    const auto update_layout = [is_portrait_mode](Frontend::EmuWindow& window) {
        const Layout::FramebufferLayout& layout = window.GetFramebufferLayout();
        window.UpdateCurrentFramebufferLayout(layout.width, layout.height, is_portrait_mode);
    };
    update_layout(render_window);
    if (secondary_window != nullptr) {
        update_layout(*secondary_window);
    }
}

void RendererBase::PreparePresentation(const Pica::PicaCore& pica) {
    using Mono3DS::Screens;
#ifdef ANDROID
    if (Frontend::paired_layout_dirty.load(std::memory_order_relaxed) &&
        Frontend::paired_layout_dirty.exchange(false)) {
        UpdateCurrentFramebufferLayout(false);
        Core::PerfStats::game_frames_updated = true;
    }
#endif
    const auto& view = PresentationWindow(render_window, secondary_window).GetFramebufferLayout();
    if (Mono3DS::watch_area_nav) {
        // The guest draws at 30 Hz. Allow intervening VBlanks, but never carry
        // a map across a scene change or show another navigation page as a map.
        if (Mono3DS::area_nav_draws.exchange(0) == 3)
            map_frames = 4;
        else if (map_frames)
            --map_frames;
        const bool show = map_frames != 0 && !Mono3DS::detector.battle;
        if (show != Mono3DS::map_visible.load()) {
            Mono3DS::map_visible = show;
            Mono3DS::layout_dirty = true;
        }
    }
    if (Mono3DS::layout_dirty.exchange(false) && view.bottom_overlay) {
        UpdateCurrentFramebufferLayout(false);
        Core::PerfStats::game_frames_updated = true;
    }
    if (Mono3DS::cursor_dirty.exchange(false))
        Core::PerfStats::game_frames_updated = true;
    if (Mono3DS::active) {
        // Android can create the initial framebuffer before the loader verifies the profile.
        if (Mono3DS::refresh && view.bottom_overlay && view.bottom_screen_enabled && !Mono3DS::peek_held &&
            !Settings::values.mono_overlay) {
            UpdateCurrentFramebufferLayout(false);
        }
        return;
    }
    if (!view.bottom_overlay) {
        if (lcd.stable || Mono3DS::manual != Screens::Auto || Mono3DS::detected != Screens::Dual) {
            lcd = {};
            Mono3DS::detected = Screens::Dual;
            Mono3DS::manual = Screens::Auto;
        }
        return;
    }

    if (Mono3DS::Oot::enabled || Mono3DS::Sun::enabled)
        return; // The gameplay callback owns the automatic layout for this revision.

    // Addresses, swaps and timing do not establish inactivity. A static map may
    // use the very same buffer throughout a game. Only suppress proven blanks.
    const auto black = [&](unsigned screen, Pica::ColorFill fill) {
        if (fill.is_enabled) {
            return (fill.raw & 0x00ffffffu) == 0;
        }
        const auto& fb = pica.regs.framebuffer_config[screen];
        const PAddr addr = fb.active_fb == 0 ? fb.address_left1 : fb.address_left2;
        const u64 bytes = static_cast<u64>(fb.stride) * fb.height.Value();
        if (!addr || !fb.width.Value() || !bytes || bytes + addr > 0xffffffffULL ||
            fb.color_format.Value() > Pica::PixelFormat::RGBA4 ||
            fb.stride < fb.width.Value() * Pica::BytesPerPixel(fb.color_format)) {
            return false;
        }
        return Rasterizer()->IsBlackFill(addr, static_cast<u32>(bytes));
    };
    const bool top_black = black(0, pica.regs_lcd.color_fill_top);
    const bool bottom_black = black(1, pica.regs_lcd.color_fill_bottom);
    if (top_black && bottom_black) {
        lcd.blackout = true;
        lcd.stable = 0;
        return; // A global fade provides no evidence of a change of primary screen.
    }

    const auto current = Mono3DS::detected.load();
    // Feed proven fills into the same conservative policy as the DS adapter.
    // Keep the existing GSP timing, drag guard and profile precedence below.
    using namespace MonoView;
    const auto surface = Resolve({bottom_black ? Confidence::Inactive :
                                  top_black ? Confidence::Confirmed : Confidence::Unknown,
                                  top_black ? Relevance::Inactive : Relevance::Essential,
                                  bottom_black ? Relevance::Inactive : Relevance::Essential}).surface;
    const auto candidate = surface == Surface::Primary ? Screens::Top :
                           surface == Surface::Secondary ? Screens::Bottom : Screens::Dual;
    if (candidate != lcd.candidate) {
        lcd.candidate = candidate;
        lcd.stable = 0;
    }
    if (lcd.stable < 120) {
        ++lcd.stable;
    }
    if (lcd.cooldown) {
        --lcd.cooldown;
    }

    auto next = current;
    if (candidate == Screens::Dual) {
        // Restore immediately. A returning touch surface gets a transient overlay
        // over uninterrupted top gameplay. Persistent content gets its own space.
        if (current == Screens::Top && !lcd.blackout) {
            next = Screens::Overlay;
        } else if (current != Screens::Overlay || lcd.blackout || lcd.stable >= 120) {
            next = Screens::Dual;
        }
    } else if (current == Screens::Overlay && candidate == Screens::Top) {
        // A returning LCD can go blank again during the dual-layout cooldown.
        // Dismiss only its cover, without moving the primary image.
        if (lcd.stable >= 2)
            next = Screens::Top;
    } else if (lcd.stable >= 18 && !lcd.cooldown) {
        next = candidate;
    } else if (current != candidate && current != Screens::Dual && current != Screens::Overlay) {
        next = Screens::Dual; // Opposite LCD woke up. Never leave it hidden during debounce.
    }
    lcd.blackout = false;
    // Do not relocate the active touch rectangle in the middle of a drag.
    if (next == current || (view.bottom_screen_enabled && (PresentationWindow(render_window, secondary_window).IsTouchHeld() || Mono3DS::dragging))) {
        return;
    }
    if (next == Screens::Dual || next == Screens::Overlay) {
        lcd.cooldown = 45;
    }
    const auto previous = Mono3DS::CurrentScreens();
    Mono3DS::detected = next;
    const auto id = Mono3DS::running_build;
    if (Mono3DS::TraceState() && id.title == 0x0004000000164800ULL && !id.revision &&
        id.text == Mono3DS::FindCaptureBuild(id.title)->text_id) {
        LOG_INFO(Render, "Mono3DS Sun LCD {} -> {} top_black={} bottom_black={}",
                 static_cast<int>(current), static_cast<int>(next), top_black, bottom_black);
    }
    if (!Mono3DS::peek_held && previous != Mono3DS::CurrentScreens()) {
        UpdateCurrentFramebufferLayout(false);
        Core::PerfStats::game_frames_updated = true;
    }
}

void RendererBase::EndFrame() {
    current_frame++;

    system.perf_stats->EndSystemFrame();
    if (Settings::values.record_frame_times && Mono3DS::Sun::enabled) {
        const auto work = system.perf_stats->GetLastSystemFrameTime();
        if (work > std::chrono::milliseconds{16})
            LOG_INFO(Render, "Sun slow frame={} work_us={}", current_frame,
                     std::chrono::duration_cast<std::chrono::microseconds>(work).count());
    }

    render_window.PollEvents();

    const bool regular_sample = current_frame % 3 == 0;
    const bool oot = Mono3DS::Oot::enabled;
    const bool sun = Mono3DS::Sun::enabled;
    // A fixed per-game presentation never consumes automatic Sun decisions.
    // Temporary peeks and manual switches still track the live context.
    if (Mono3DS::process_id && PresentationWindow(render_window, secondary_window).GetFramebufferLayout().bottom_overlay &&
        (!sun || Mono3DS::preset_mode == Mono3DS::Screens::Auto) &&
        ((oot || sun) ? regular_sample : Mono3DS::detector.ShouldSample(regular_sample))) {
        using SampleClock = std::chrono::steady_clock;
        const bool measure_sun = sun && Settings::values.record_frame_times;
        const auto started = measure_sun ? SampleClock::now() : SampleClock::time_point{};
        const auto process = system.Kernel().GetProcessById(Mono3DS::process_id);
        const auto read = [this, &process](u32 address) -> std::optional<u32> {
            auto& memory = system.Memory();
            if (!process || !memory.IsValidVirtualAddress(*process, address))
                return std::nullopt;
            return memory.Read32(*process, address);
        };
        if (Mono3DS::refresh)
            Mono3DS::RestoreFieldModules(read);
        if (sun) {
            const auto next = Mono3DS::Sun::detector.Sample(read);
            const auto kind = Mono3DS::PresentationPanel(Mono3DS::Sun::detector.PanelFor(next, read));
            if (measure_sun && Mono3DS::Sun::detector.transfer_samples == 1)
                LOG_INFO(Render, "Sun bridge from={} module={} layers={}",
                         static_cast<int>(Mono3DS::Sun::scene.load()),
                         static_cast<int>(Mono3DS::Sun::detector.module), read(0x63dd68).value_or(0));
            if (measure_sun) {
                static thread_local std::chrono::nanoseconds elapsed{};
                static thread_local unsigned samples{};
                elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(SampleClock::now() - started);
                if (++samples == 120) {
                    LOG_INFO(Render, "Mono3DS Sun detector mean {} ns over 120 samples",
                             elapsed.count() / samples);
                    samples = 0;
                    elapsed = {};
                }
            }
            if ((next != Mono3DS::Sun::scene || kind != Mono3DS::panel) &&
                !PresentationWindow(render_window, secondary_window).IsTouchHeld() && !Mono3DS::dragging) {
                const bool layout_changed = kind != Mono3DS::panel ||
                    !Mono3DS::Sun::SamePresentation(Mono3DS::Sun::scene.load(), next);
                Mono3DS::focus = kind == Mono3DS::Panel::ConfirmDialog ? 1 :
                    kind == Mono3DS::Panel::HeldSource && Mono3DS::held_mask
                    ? static_cast<int>(std::countr_zero(Mono3DS::held_mask.load())) : 0;
                if (kind == Mono3DS::Panel::Team && Mono3DS::replacement) {
                    for (int i = 1; i < Mono3DS::team_count; ++i) {
                        if (Mono3DS::team[i].hp) {
                            Mono3DS::focus = i;
                            break;
                        }
                    }
                }
                Mono3DS::panel = kind;
                Mono3DS::Sun::scene = next;
                Mono3DS::detected = Mono3DS::Sun::LayoutFor(next);
                const auto before_layout = measure_sun ? SampleClock::now() : SampleClock::time_point{};
                if (layout_changed && !Mono3DS::peek_held &&
                    Mono3DS::manual == Mono3DS::Screens::Auto && Mono3DS::preset_mode == Mono3DS::Screens::Auto) {
                    UpdateCurrentFramebufferLayout(false);
                    Core::PerfStats::game_frames_updated = true;
                }
                if (measure_sun && layout_changed) {
                    const auto cost = std::chrono::duration_cast<std::chrono::microseconds>(
                        SampleClock::now() - before_layout);
                    LOG_INFO(Render, "Sun presentation frame={} update_us={}", current_frame, cost.count());
                }
                if (measure_sun && next == Mono3DS::Sun::Scene::Unknown) {
                    LOG_INFO(Render, "Sun transition module={} layers={} ui={:x}/{:x}/{:x}/{:x}",
                             static_cast<int>(Mono3DS::Sun::detector.module),
                             read(0x63dd68).value_or(0), read(0x67293c).value_or(0),
                             read(0x67294c).value_or(0), read(0x6729ac).value_or(0),
                             read(0x6729bc).value_or(0));
                }
                if (Mono3DS::TraceState()) {
                    const auto& frame = PresentationWindow(render_window, secondary_window).GetFramebufferLayout();
                    LOG_INFO(Render, "Mono3DS Sun scene {} preset={} manual={} top={} bottom={} panel={} rect={}x{}",
                             static_cast<int>(next), Mono3DS::Value(Mono3DS::Mode),
                             static_cast<int>(Mono3DS::manual.load()), frame.top_screen_enabled,
                             frame.bottom_screen_enabled, static_cast<int>(frame.mono_panel),
                             frame.bottom_screen.GetWidth(), frame.bottom_screen.GetHeight());
                }
            }
        } else if (oot) {
            const auto next = Mono3DS::Oot::detector.Sample(read);
            if (next != Mono3DS::detected && !PresentationWindow(render_window, secondary_window).IsTouchHeld() && !Mono3DS::dragging) {
                const auto previous = Mono3DS::CurrentScreens();
                // A manually visible LCD stays visible, but its touch rectangle
                // changes when entering or leaving the map and equipment pages.
                const bool resized = (Mono3DS::peek_held || previous == Mono3DS::Screens::Overlay) &&
                    (next == Mono3DS::Screens::Overlay || Mono3DS::detected == Mono3DS::Screens::Overlay);
                Mono3DS::detected = next;
                if (resized || (!Mono3DS::peek_held && previous != Mono3DS::CurrentScreens())) {
                    UpdateCurrentFramebufferLayout(false);
                    Core::PerfStats::game_frames_updated = true;
                }
                if (Mono3DS::TraceState()) {
                    LOG_INFO(Render, "Mono3DS AQEE {}", next == Mono3DS::Screens::Top ? "play" :
                             next == Mono3DS::Screens::Overlay ? "pause" : "fallback");
                }
            }
        } else if (Mono3DS::detector.Tick(read, regular_sample) || Mono3DS::refresh) {
            const auto scene = Mono3DS::detector.current;
            const bool watch = scene == Mono3DS::State::Field &&
                               Mono3DS::detector.profile &&
                               Mono3DS::detector.profile->ui == Mono3DS::Interface::Hoenn &&
                               Mono3DS::Value(Mono3DS::MapEnabled) && !Mono3DS::Value(Mono3DS::Mode);
            if (Mono3DS::watch_area_nav.exchange(watch) != watch) {
                Mono3DS::area_nav_draws = 0;
                Mono3DS::map_visible = false;
                map_frames = 0;
            }
            const auto kind = Mono3DS::PresentationPanel(scene == Mono3DS::State::NativeMenu ? Mono3DS::Panel::Pause
                            : scene == Mono3DS::State::FieldReceipt ? Mono3DS::Panel::Notice
                            : scene == Mono3DS::State::FieldBag ? Mono3DS::Panel::BagRows
                            : scene == Mono3DS::State::ItemDialog ? Mono3DS::Panel::ItemDialog
                            : scene == Mono3DS::State::QuantityDialog ? Mono3DS::Panel::QuantityDialog
                            : scene == Mono3DS::State::ConfirmDialog ? Mono3DS::Panel::ConfirmDialog
                            : scene == Mono3DS::State::SummaryCard ? Mono3DS::Panel::SummaryCard
                            : scene == Mono3DS::State::FieldSource ? Mono3DS::Panel::HeldSource
                            : scene == Mono3DS::State::FieldGrid ? Mono3DS::Panel::FieldTeam
                            : scene == Mono3DS::State::FieldOrder ? Mono3DS::Panel::OrderSource
                            : scene == Mono3DS::State::FieldSwap ? Mono3DS::Panel::OrderTarget
                            : scene == Mono3DS::State::FieldTransfer ? Mono3DS::Panel::HeldTarget
                            : scene == Mono3DS::State::FieldCommands ? Mono3DS::Panel::FieldActions
                            : scene == Mono3DS::State::FieldItems ? Mono3DS::Panel::HeldActions
                            : scene == Mono3DS::State::Pockets ? Mono3DS::Panel::Pockets
                            : scene == Mono3DS::State::Inventory ? Mono3DS::Panel::Inventory
                            : scene == Mono3DS::State::Use ? Mono3DS::Panel::Use
                            : scene == Mono3DS::State::RestoreItems ? Mono3DS::Panel::RestoreItems
                            : scene == Mono3DS::State::MemberActions ? Mono3DS::Panel::MemberActions
                            : scene == Mono3DS::State::NextMember ? Mono3DS::Panel::Choice
                            : scene == Mono3DS::State::Team ? Mono3DS::Panel::Team
                            : scene == Mono3DS::State::BattleActions ? Mono3DS::Panel::Actions
                            : scene == Mono3DS::State::Moves ? Mono3DS::Panel::Moves
                                                            : Mono3DS::Panel::Full);
            const bool visible = Mono3DS::ShowTouch(scene);
            const auto mode = Mono3DS::Presentation(scene);
            const bool mode_changed = Mono3DS::original.exchange(mode) != mode;
            const auto& view = PresentationWindow(render_window, secondary_window).GetFramebufferLayout();
            Mono3DS::panel = kind;
            Settings::values.mono_overlay = visible;
            // Keep the live automatic decision underneath a manual peek. Closing
            // it rebuilds the layout from these values, even after nested pages.
            if (!Mono3DS::peek_held && (Mono3DS::refresh || view.minimap ||
                view.bottom_screen_enabled != visible ||
                (visible && (view.mono_panel != kind || mode_changed)))) {
                UpdateCurrentFramebufferLayout(false);
            }
            // Capture only transitions, including failed recognition on the handheld.
            const auto& detector = Mono3DS::detector;
            if (Mono3DS::TraceState() && detector.profile) {
                const auto& addr = detector.profile->addresses;
                const auto word = [&](u32 at) { return read(at).value_or(0); };
                LOG_INFO(Render, "Mono3DS state {} battle={} ui={:x},{:x},{:x},{:x},{} "
                                 "cursor={:x},{:x} mode={} top={} bottom={} panel={}",
                         static_cast<int>(scene), detector.battle != 0, word(addr[0]), word(addr[1]),
                         word(addr[2]), word(addr[3]), word(addr[4]), word(detector.profile->cursor),
                         word(detector.profile->cursor + 0x10),
                         static_cast<int>(mode), view.top_screen_enabled, view.bottom_screen_enabled,
                         static_cast<int>(view.mono_panel));
            }
            Mono3DS::refresh = false;
        }
    }

    // Use resolved UI state. Framebuffer address swaps, HID reads and
    // throttling are not evidence that a game requires user interaction.
    {
        using namespace Mono3DS;
        using MonoInput::Wait;
        static thread_local MonoInput::Tracker waits;
        static thread_local unsigned last_edges{};
        if (current_frame == 1)
            waits = {};
        const auto& view = PresentationWindow(render_window, secondary_window).GetFramebufferLayout();
        const auto kind = view.mono_panel;
        const auto context = sun ? unsigned(Sun::scene.load()) :
            active ? unsigned(detector.current) : unsigned(detected.load());
        const bool keyboard = (sun && Sun::scene == Sun::Scene::Keyboard) ||
            (active && (original == Original::Keyboard || text_input));
        const auto prompt = keyboard ? Wait::Keyboard : kind == Panel::Moves ? Wait::Moves :
            kind != Panel::Full || (oot && detected == Screens::Overlay) ? Wait::Choice :
            Wait::Unknown;
        const auto count = MonoInput::edges.load(std::memory_order_relaxed);
        const bool touch = MonoInput::touching.load(std::memory_order_relaxed);
        const auto result = waits.Observe(prompt, context, count != last_edges || touch, touch,
                                          view.bottom_screen_enabled && !view.minimap);
        last_edges = count;
        if (MonoInput::observed.load(std::memory_order_relaxed) != result) {
            MonoInput::observed = result;
            static const bool trace = std::getenv("MONO_WAIT_TRACE") != nullptr;
            if (trace)
                LOG_INFO(Render, "Input context frame={} wait={} panel={} state={}",
                         current_frame, MonoInput::Name(result), int(kind), context);
        }
    }

    // Wait for the GPU to finish and to be at most one game frame behind.
    // Below 60 FPS a guest frame spans several VBlanks, and its GPU work may still run while the
    // next one is emulated.
    const u64 game_frames = system.perf_stats->GetGameFrameCount();
    if (game_frames != limited_game_frames) {
        limited_game_frames = game_frames;
        if (Settings::values.use_limit_frames_ahead_of_gpu.GetValue()) {
            LimitFramesAheadOfGpu();
        }
    }

    system.frame_limiter.DoFrameLimiting(system.CoreTiming().GetGlobalTimeUs());

    // On fast enough devices, the time limiter sleep spans most of the 16ms period
    // between VBlank events. If an input event lands in that period, then the change
    // will not reflect in HID until the next HID event. For applications that only
    // check the input just after VBlank, it will cause them to lose the event until
    // the next frame. Sacrifice HID timing accuracy for input latency by triggering
    // the event just after VBlank (frame limiting behaviour is not accurate anyways).
    if (const auto hid = Service::HID::GetModule(system)) {
        hid->RestartPadUpdates();
    }

    system.perf_stats->BeginSystemFrame();
}

bool RendererBase::IsScreenshotPending() const {
    return settings.screenshot_requested;
}

void RendererBase::RequestScreenshot(void* data, std::function<void(bool)> callback,
                                     const Layout::FramebufferLayout& layout) {
    if (settings.screenshot_requested) {
        LOG_ERROR(Render, "A screenshot is already requested or in progress, ignoring the request");
        return;
    }
    settings.screenshot_bits = data;
    settings.screenshot_complete_callback = callback;
    settings.screenshot_framebuffer_layout = layout;
    settings.screenshot_requested = true;
}
} // namespace VideoCore
