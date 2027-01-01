// Mono3DS Lite GLES adaptation of Azahar #2918 and #2923 (GPL-3.0-or-later).
// Only discard values that the current GLSL generator cannot consume.
#pragma once
#include "video_core/shader/generator/pica_fs_config.h"

namespace H36Shader {
using Stage = Pica::TexturingRegs::TevStageConfig;
constexpr unsigned Inputs(Stage::Operation op) {
    using Op = Stage::Operation;
    switch (op) {
    case Op::Replace: return 1;
    case Op::Modulate:
    case Op::Add:
    case Op::AddSigned:
    case Op::Subtract:
    case Op::Dot3_RGB:
    case Op::Dot3_RGBA: return 2;
    default: return 3;
    }
}

inline void Normalize(Pica::Shader::FSConfig& config) {
    auto& stages = config.texture.tev_stages;
    for (unsigned i = 0; i < stages.size(); ++i) {
        auto& raw = stages[i];
        const Stage stage = raw;
        const unsigned rgb = Inputs(stage.color_op);
        const unsigned alpha = Inputs(stage.alpha_op);
        // Stage zero resolves Previous through source 3, even for Replace.
        const auto mask = [i](unsigned count) {
            return ((1u << (4 * count)) - 1u) | (i == 0 ? 0xf00u : 0u);
        };
        raw.sources_raw &= mask(rgb) | (mask(alpha) << 16);
        raw.modifiers_raw &= ((1u << (4 * rgb)) - 1u) |
                             (((1u << (4 * alpha)) - 1u) << 12);
    }
    auto& l = config.lighting;
    if (!l.enable) return;
    using Lights = Pica::LightingRegs;
    const bool supported = Lights::IsLightingSamplerSupported(
        l.config, Lights::LightingSampler::SpotlightAttenuation);
    bool any_spot = false;
    for (auto& light : l.lights) {
        if (!supported) light.spot_atten_enable.Assign(0);
        any_spot |= light.spot_atten_enable != 0;
    }
    if (!any_spot) l.lut_sp = {};
}
} // namespace H36Shader

