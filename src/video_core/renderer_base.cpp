// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/mono_profile.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "core/hle/service/hid/hid.h"
#include "core/tracer/recorder.h"
#include "video_core/debug_utils/debug_utils.h"
#include "video_core/renderer_base.h"

namespace VideoCore {

RendererBase::RendererBase(Core::System& system_, Frontend::EmuWindow& window,
                           Frontend::EmuWindow* secondary_window_)
    : system{system_}, render_window{window}, secondary_window{secondary_window_} {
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
                             : render_window.GetFramebufferLayout().GetScalingRatio();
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

void RendererBase::EndFrame() {
    current_frame++;

    system.perf_stats->EndSystemFrame();

    render_window.PollEvents();

    const bool regular_sample = current_frame % 3 == 0;
    if (Mono3DS::process_id && render_window.GetFramebufferLayout().bottom_overlay &&
        Mono3DS::detector.ShouldSample(regular_sample)) {
        const auto process = system.Kernel().GetProcessById(Mono3DS::process_id);
        const auto read = [this, &process](u32 address) -> std::optional<u32> {
            auto& memory = system.Memory();
            if (!process || !memory.IsValidVirtualAddress(*process, address))
                return std::nullopt;
            return memory.Read32(*process, address);
        };
        const bool changed = Mono3DS::detector.Tick(read, regular_sample);
        if (changed || Mono3DS::refresh) {
            const auto scene = Mono3DS::detector.current;
            const auto kind = scene == Mono3DS::State::NativeMenu ? Mono3DS::Panel::Pause
                            : scene == Mono3DS::State::BattleActions ? Mono3DS::Panel::Actions
                            : scene == Mono3DS::State::Moves ? Mono3DS::Panel::Moves
                                                            : Mono3DS::Panel::Full;
            const bool visible = Mono3DS::ShowTouch(scene);
            const auto mode = Mono3DS::Presentation(scene);
            const bool mode_changed = Mono3DS::original.exchange(mode) != mode;
            const auto& view = render_window.GetFramebufferLayout();
            Mono3DS::panel = kind;
            Settings::values.mono_overlay = visible;
            if (Mono3DS::refresh || view.bottom_screen_enabled != visible ||
                (visible && (view.mono_panel != kind || mode_changed))) {
                UpdateCurrentFramebufferLayout(false);
            }
            // Capture only transitions, including failed recognition on the handheld.
            const auto& detector = Mono3DS::detector;
            if (detector.profile) {
                const auto& addr = detector.profile->addresses;
                const auto word = [&](u32 at) { return read(at).value_or(0); };
                LOG_INFO(Render, "Mono3DS state {} battle={} ui={:x},{:x},{:x},{:x},{} "
                                 "cursor={:x},{:x} mode={} top={} bottom={} panel={}",
                         static_cast<int>(scene), detector.battle != 0, word(addr[0]), word(addr[1]),
                         word(addr[2]), word(addr[3]), word(addr[4]), word(0x623890), word(0x6238a0),
                         static_cast<int>(mode), view.top_screen_enabled, view.bottom_screen_enabled,
                         static_cast<int>(view.mono_panel));
            }
            Mono3DS::refresh = false;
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
