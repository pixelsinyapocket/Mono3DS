// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <android/native_window_jni.h>
#include "common/android_utils.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/frontend/mono_panel.h"
#include "input_common/main.h"
#include "jni/emu_window/emu_window.h"
#include "jni/id_cache.h"
#include "jni/input_manager.h"
#include "network/network.h"
#include "video_core/renderer_base.h"

bool EmuWindow_Android::OnSurfaceChanged(ANativeWindow* surface) {
    int temp_width = (surface == nullptr) ? 0 : ANativeWindow_getWidth(surface);
    int temp_height = (surface == nullptr) ? 0 : ANativeWindow_getHeight(surface);
    if (render_window == surface && temp_width == window_width && temp_height == window_height) {
        return false;
    }
    StopPresenting();
    window_width = temp_width;
    window_height = temp_height;
    render_window = surface;
    window_info.type = Frontend::WindowSystemType::Android;
    window_info.render_surface = surface;
    OnFramebufferSizeChanged();
    return true;
}

bool EmuWindow_Android::OnTouchEvent(int x, int y, bool pressed) {
    if (pressed) {
        return TouchPressed((unsigned)std::max(x, 0), (unsigned)std::max(y, 0));
    }

    TouchReleased();
    return true;
}

void EmuWindow_Android::OnTouchMoved(int x, int y) {
    TouchMoved((unsigned)std::max(x, 0), (unsigned)std::max(y, 0));
}

Frontend::EmuWindow::CursorInfo EmuWindow_Android::GetCursorInfo() const {
    if (!cursor_enabled.load())
        return Frontend::EmuWindow::GetCursorInfo();
    const auto& layout = GetFramebufferLayout();
    if (layout.minimap || !layout.bottom_overlay || !layout.bottom_screen_enabled ||
        layout.mono_panel != Mono3DS::Panel::Full)
        return {};
    const auto& rect = layout.bottom_screen;
    return {true, cursor_x.load() * (rect.GetWidth() - 1),
            cursor_y.load() * (rect.GetHeight() - 1)};
}

void EmuWindow_Android::SetCursorEnabled(bool enabled) {
    cursor_enabled = false;
    if (cursor_down.exchange(false))
        TouchReleased();
    stick_x = stick_y = 0.f;
    cursor_enabled = enabled;
    Mono3DS::cursor_override = enabled;
}

bool EmuWindow_Android::CursorButton(int button, bool pressed) {
    if (button != InputManager::N3DS_BUTTON_A && button != InputManager::N3DS_BUTTON_B)
        return false;
    const bool confirm = button == InputManager::N3DS_BUTTON_A;
    bool& captured = confirm ? consume_a : consume_b;
    if (!pressed) {
        if (!captured)
            return false;
        captured = false;
        if (confirm && cursor_down.exchange(false))
            TouchReleased();
        return true;
    }
    if (captured)
        return true;
    if (!cursor_enabled)
        return false;
    const auto cursor = GetCursorInfo();
    if (!cursor.visible)
        return false;
    captured = true;
    if (confirm) {
        const auto& rect = GetFramebufferLayout().bottom_screen;
        cursor_down = TouchPressed(rect.left + static_cast<u32>(cursor.projected_x),
                                   rect.top + static_cast<u32>(cursor.projected_y));
    } else {
        SetCursorEnabled(false);
    }
    return true;
}

bool EmuWindow_Android::CursorStick(float x, float y) {
    if (!cursor_enabled || !GetCursorInfo().visible)
        return false;
    stick_x = std::abs(x) > 0.18f ? x : 0.f;
    stick_y = std::abs(y) > 0.18f ? y : 0.f;
    return true;
}

void EmuWindow_Android::AdvanceCursor() {
    if (!GetCursorInfo().visible) {
        SetCursorEnabled(false);
        return;
    }
    // Normalized units, equivalent to six native touch pixels per VBlank.
    cursor_x = std::clamp(cursor_x.load() + stick_x.load() * (6.f / 320), 0.f, 1.f);
    cursor_y = std::clamp(cursor_y.load() + stick_y.load() * (6.f / 240), 0.f, 1.f);
    if (cursor_down.load()) {
        const auto cursor = GetCursorInfo();
        const auto& rect = GetFramebufferLayout().bottom_screen;
        TouchMoved(rect.left + static_cast<u32>(cursor.projected_x),
                   rect.top + static_cast<u32>(cursor.projected_y));
    }
}

void EmuWindow_Android::ReportFrameWork() {
    if (is_secondary) {
        return;
    }
    if (cursor_enabled.load())
        AdvanceCursor();
    auto& system = Core::System::GetInstance();
    if (!system.perf_stats) {
        return;
    }

    // The way the emulator works causes Android to see the thread do a big
    // CPU burst followed by a sleep (due to the frame limiter). This makes
    // the OS see the thread sleeping for a long time, and puts it on slow
    // cores with reduced frequency, then when the next burst happens it
    // may do so in the slow core.
    // To prevent this we hint the OS that we are targetting half of what
    // the current frame time took so that it puts us in the beefy cores.
    constexpr double TARGET_RATIO = 0.5;

    const double frame_limit = Settings::GetFrameLimit();
    const double speed = frame_limit > 0 ? frame_limit / 100.0 : 1.0;
    const std::chrono::duration<double> frame_time{1.0 / (SCREEN_REFRESH_RATE * speed)};
    const auto target =
        std::chrono::duration_cast<std::chrono::nanoseconds>(frame_time * TARGET_RATIO);
    if (!performance_hint) {
        performance_hint = std::make_unique<PerformanceHintSession>(target);
    }
    performance_hint->ReportWork(system.perf_stats->GetLastSystemFrameTime(), target);
}

void EmuWindow_Android::OnFramebufferSizeChanged() {
    const bool is_portrait_mode = (AndroidUtils::IsPortraitMode() && !is_secondary);
    UpdateCurrentFramebufferLayout(window_width, window_height, is_portrait_mode);
}

EmuWindow_Android::EmuWindow_Android(ANativeWindow* surface, bool is_secondary)
    : EmuWindow{is_secondary}, host_window(surface) {
    LOG_DEBUG(Frontend, "Initializing EmuWindow_Android");
    if (!surface) {
        LOG_CRITICAL(Frontend, "surface is nullptr");
        return;
    }

    window_width = ANativeWindow_getWidth(surface);
    window_height = ANativeWindow_getHeight(surface);
}

EmuWindow_Android::~EmuWindow_Android() {
    DestroyWindowSurface();
    DestroyContext();
}

void EmuWindow_Android::MakeCurrent() {
    core_context->MakeCurrent();
}

void EmuWindow_Android::DoneCurrent() {
    core_context->DoneCurrent();
}
