// Copyright 2022-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <unordered_map>
#include <variant>
#include "common/hash.h"
#include "common/settings.h"
#include "core/frontend/emu_window.h"
#include "video_core/pica/shader_setup.h"
#include "video_core/renderer_opengl/gl_driver.h"
#include "video_core/renderer_opengl/gl_resource_manager.h"
#include "video_core/renderer_opengl/gl_shader_disk_cache.h"
#include "video_core/renderer_opengl/gl_shader_manager.h"
#include "h36s_timing.h"
#ifdef MONO3DS_H36S
#include "h36_prepare.h"

#endif
#include "video_core/renderer_opengl/gl_state.h"
#include "video_core/shader/generator/glsl_fs_shader_gen.h"
#include "video_core/shader/generator/glsl_shader_gen.h"
#include "video_core/shader/generator/profile.h"

#ifdef MONO3DS_H36S
#include "h36_pipeline_trial.h"
#endif
using namespace Pica::Shader::Generator;
using Pica::Shader::FSConfig;

namespace OpenGL {

static u64 GetUniqueIdentifier(const Pica::RegsInternal& regs, const ProgramCode& code) {
    std::size_t hash = 0;
    u64 regs_uid =
        Common::ComputeHash64(regs.reg_array.data(), Pica::RegsInternal::NUM_REGS * sizeof(u32));
    hash = Common::HashCombine(hash, regs_uid);

    if (code.size() > 0) {
        u64 code_uid = Common::ComputeHash64(code.data(), code.size() * sizeof(u32));
        hash = Common::HashCombine(hash, code_uid);
    }

    return hash;
}

static OGLProgram GeneratePrecompiledProgram(const ShaderDiskCacheDump& dump,
                                             const std::set<GLenum>& supported_formats,
                                             bool separable) {

    if (supported_formats.find(dump.binary_format) == supported_formats.end()) {
        LOG_INFO(Render_OpenGL, "Precompiled cache entry with unsupported format - removing");
        return {};
    }

    auto shader = OGLProgram();
    shader.handle = glCreateProgram();
    if (separable) {
        glProgramParameteri(shader.handle, GL_PROGRAM_SEPARABLE, GL_TRUE);
    }
    glProgramBinary(shader.handle, dump.binary_format, dump.binary.data(),
                    static_cast<GLsizei>(dump.binary.size()));

    GLint link_status{};
    glGetProgramiv(shader.handle, GL_LINK_STATUS, &link_status);
    if (link_status == GL_FALSE) {
        LOG_INFO(Render_OpenGL, "Precompiled cache rejected by the driver - removing");
        return {};
    }

    return shader;
}

static std::set<GLenum> GetSupportedFormats() {
    std::set<GLenum> supported_formats;

    GLint num_formats{};
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &num_formats);

    std::vector<GLint> formats(num_formats);
    glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, formats.data());

    for (const GLint format : formats)
        supported_formats.insert(static_cast<GLenum>(format));
    return supported_formats;
}

static std::tuple<PicaVSConfig, Pica::ShaderSetup> BuildVSConfigFromRaw(
    const ShaderDiskCacheRaw& raw, const Driver& driver, bool accurate_mul) {
    Pica::ProgramCode program_code{};
    Pica::SwizzleData swizzle_data{};
    std::copy_n(raw.GetProgramCode().begin(), Pica::MAX_PROGRAM_CODE_LENGTH, program_code.begin());
    std::copy_n(raw.GetProgramCode().begin() + Pica::MAX_PROGRAM_CODE_LENGTH,
                Pica::MAX_SWIZZLE_DATA_LENGTH, swizzle_data.begin());
    Pica::ShaderSetup setup;
    setup.UpdateProgramCode(program_code);
    setup.UpdateSwizzleData(swizzle_data);

    return {PicaVSConfig{raw.GetRawShaderConfig(), setup}, setup};
}

/**
 * An object representing a shader program staging. It can be either a shader object or a program
 * object, depending on whether separable program is used.
 */
class OGLShaderStage {
public:
    explicit OGLShaderStage(bool separable) {
        if (separable) {
            shader_or_program = OGLProgram();
        } else {
            shader_or_program = OGLShader();
        }
    }

    void Create(const char* source, GLenum type) {
        H36_TIME(stage_compile);
        if (shader_or_program.index() == 0) {
            std::get<OGLShader>(shader_or_program).Create(source, type);
        } else {
            OGLShader shader;
            shader.Create(source, type);
            OGLProgram& program = std::get<OGLProgram>(shader_or_program);
            program.Create(true, std::array{shader.handle});
        }
#ifdef MONO3DS_H36S
        const auto ms = std::chrono::duration<double, std::milli>(
            H36Timing::Clock::now() - time_stage_compile.start).count();
        std::fprintf(stderr, "[Mono3DS D41] compile stage=%s handle=%u bytes=%zu ms=%.1f\n",
                         type == GL_VERTEX_SHADER ? "VS" : type == GL_FRAGMENT_SHADER ? "FS" : "GS",
                         GetHandle(), std::strlen(source), ms);
#endif
    }

    GLuint GetHandle() const {
        if (shader_or_program.index() == 0) {
            return std::get<OGLShader>(shader_or_program).handle;
        } else {
            return std::get<OGLProgram>(shader_or_program).handle;
        }
    }

    void Inject(OGLProgram&& program) {
        shader_or_program = std::move(program);
    }

private:
    std::variant<OGLShader, OGLProgram> shader_or_program;
};

class TrivialVertexShader {
public:
    explicit TrivialVertexShader(const Driver& driver, bool separable) : program(separable) {
        const auto code =
            GLSL::GenerateTrivialVertexShader(driver.HasClipCullDistance(), separable);
        program.Create(code.c_str(), GL_VERTEX_SHADER);
    }
    GLuint Get() const {
        return program.GetHandle();
    }

private:
    OGLShaderStage program;
};

template <typename KeyConfigType, auto CodeGenerator, GLenum ShaderType>
class ShaderCache {
public:
    explicit ShaderCache(bool separable_) : separable{separable_} {}
    ~ShaderCache() = default;

#ifdef MONO3DS_H36S
    GLuint FindStage(u64 key) const {
        auto it = handles.find(key);
        return it == handles.end() ? 0 : it->second;
    }
#endif
    template <typename... Args>
    std::tuple<u64, GLuint, std::optional<std::string>> Get(const KeyConfigType& config,
                                                            Args&&... args) {
#ifdef MONO3DS_H36S
        if (!separable && !Settings::values.use_disk_shader_cache) {
            const auto key = config.Hash();
            if (const auto hit = handles.find(key); hit != handles.end())
                return {key, hit->second, std::nullopt};
            auto source = CodeGenerator(config, args...);
            const auto fingerprint = Common::ComputeHash64(source.data(), source.size());
            GLuint handle;
            if (const auto hit = sources.find(source); hit != sources.end()) {
                handle = hit->second;
                ++H36Timing::times.stage_reuse;
            } else {
                auto& stage = shaders.try_emplace(key, false).first->second;
                stage.Create(source.c_str(), ShaderType);
                handle = stage.GetHandle();
                // Cap the secondary lookup. Stage ownership stays in shaders.
                if (handle && source.size() <= source_budget) {
                    source_budget -= source.size();
                    sources.emplace(std::move(source), handle);
                }
            }
            std::fprintf(stderr, "[Mono3DS D41] %s key=%zx source=%zx handle=%u\n",
                         ShaderType == GL_FRAGMENT_SHADER ? "FS" : "GS", size_t(key),
                         size_t(fingerprint), handle);
            handles.emplace(key, handle);
            return {key, handle, std::nullopt};
        }
#endif
        auto [iter, new_shader] = shaders.try_emplace(config.Hash(), separable);
        OGLShaderStage& cached_shader = iter->second;
        std::optional<std::string> result{};
        if (new_shader) {
            result = CodeGenerator(config, args...);
            cached_shader.Create(result->c_str(), ShaderType);
        }
        return {iter->first, cached_shader.GetHandle(), std::move(result)};
    }

    void Inject(const KeyConfigType& key, OGLProgram&& program) {
        OGLShaderStage stage{separable};
        stage.Inject(std::move(program));
        shaders.emplace(key.Hash(), std::move(stage));
    }

    void Inject(const KeyConfigType& key, OGLShaderStage&& stage) {
        shaders.emplace(key.Hash(), std::move(stage));
    }

private:
    bool separable;
    std::unordered_map<u64, OGLShaderStage> shaders;
#ifdef MONO3DS_H36S
    std::unordered_map<u64, GLuint> handles;
    std::unordered_map<std::string, GLuint> sources;
    std::size_t source_budget = 1024 * 1024;
#endif
};

// This is a cache designed for shaders translated from PICA shaders. The first cache matches the
// config structure like a normal cache does. On cache miss, the second cache matches the generated
// GLSL code. The configuration is like this because there might be leftover code in the PICA shader
// program buffer from the previous shader, which is hashed into the config, resulting several
// different config values from the same shader program.
template <typename KeyConfigType, typename ExtraConfigType,
          std::string (*CodeGenerator)(const Pica::ShaderSetup&, const KeyConfigType&,
                                       const ExtraConfigType&),
          GLenum ShaderType>
class ShaderDoubleCache {
public:
    explicit ShaderDoubleCache(bool _separable) : separable{_separable} {}
    std::tuple<u64, GLuint, std::optional<std::string>> Get(const KeyConfigType& key,
                                                            const ExtraConfigType& extra,
                                                            const Pica::ShaderSetup& setup) {
        std::optional<std::string> result{};
        const size_t key_hash = key.Hash();
        auto map_it = shader_map.find(key_hash);
        if (map_it == shader_map.end()) {
            auto program = Common::HashableString(CodeGenerator(setup, key, extra));
            if (program.empty()) {
                shader_map[key_hash] = nullptr;
                return {0, 0, std::nullopt};
            }

            const auto fingerprint = program.Hash();
            auto [iter, new_shader] = shader_cache.try_emplace(fingerprint, separable);
            OGLShaderStage& cached_shader = iter->second;
            if (new_shader) {
                result = std::move(program);
                cached_shader.Create((*result).c_str(), ShaderType);
            }
#ifdef MONO3DS_H36S
            std::fprintf(stderr, "[Mono3DS D41] VS key=%zx source=%zx handle=%u\n",
                         key_hash, size_t(fingerprint), cached_shader.GetHandle());
#endif
            shader_map[key_hash] = &cached_shader;
            return {key_hash, cached_shader.GetHandle(), std::move(result)};
        }

        if (map_it->second == nullptr) {
            return {0, 0, std::nullopt};
        }

        return {key_hash, map_it->second->GetHandle(), std::nullopt};
    }

    void Inject(const KeyConfigType& key, std::string decomp, OGLProgram&& program) {
        OGLShaderStage stage{separable};
        stage.Inject(std::move(program));
        auto decomp_hash = Common::HashableString(std::move(decomp));
        const auto iter = shader_cache.emplace(decomp_hash.Hash(), std::move(stage)).first;
        OGLShaderStage& cached_shader = iter->second;
        shader_map.insert_or_assign(key.Hash(), &cached_shader);
    }

    void Inject(const KeyConfigType& key, std::string decomp, OGLShaderStage&& stage) {
        auto decomp_hash = Common::HashableString(std::move(decomp));
        const auto iter = shader_cache.emplace(decomp_hash.Hash(), std::move(stage)).first;
        OGLShaderStage& cached_shader = iter->second;
        shader_map.insert_or_assign(key.Hash(), &cached_shader);
    }

private:
    bool separable;
    std::unordered_map<u64, OGLShaderStage*> shader_map;
    std::unordered_map<u64, OGLShaderStage> shader_cache;
};

using ProgrammableVertexShaders =
    ShaderDoubleCache<PicaVSConfig, ExtraVSConfig, &GLSL::GenerateVertexShader, GL_VERTEX_SHADER>;

using FixedGeometryShaders =
    ShaderCache<PicaFixedGSConfig, &GLSL::GenerateFixedGeometryShader, GL_GEOMETRY_SHADER>;

using FragmentShaders = ShaderCache<FSConfig, &GLSL::GenerateFragmentShader, GL_FRAGMENT_SHADER>;

class ShaderProgramManager::Impl {
public:
    explicit Impl(const Driver& driver, u64 title_id, bool separable)
        : separable(separable), programmable_vertex_shaders(separable),
          trivial_vertex_shader(driver, separable), fixed_geometry_shaders(separable),
          fragment_shaders(separable), disk_cache(title_id, separable) {
#ifdef MONO3DS_H36S
        if (!separable && !Settings::values.use_disk_shader_cache) trial.Start();
#endif
        if (separable) {
            pipeline.Create();
        }
        profile = Pica::Shader::Profile{
            .has_separable_shaders = separable,
            .has_clip_planes = driver.HasClipCullDistance(),
            .has_geometry_shader = true,
            .has_custom_border_color = true,
            .has_fragment_shader_interlock = driver.HasArbFragmentShaderInterlock(),
            // TODO: This extension requires GLSL 450 / OpenGL 4.5 context.
            .has_fragment_shader_barycentric = false,
            .has_blend_minmax_factor = driver.HasBlendMinMaxFactor(),
            .has_minus_one_to_one_range = true,
            .has_logic_op = !driver.IsOpenGLES(),
            .has_gl_ext_framebuffer_fetch = driver.HasExtFramebufferFetch(),
            .has_gl_arm_framebuffer_fetch = driver.HasArmShaderFramebufferFetch(),
            .has_gl_nv_fragment_shader_interlock = driver.HasNvFragmentShaderInterlock(),
            .has_gl_intel_fragment_shader_ordering = driver.HasIntelFragmentShaderOrdering(),
            // TODO: This extension requires GLSL 450 / OpenGL 4.5 context.
            .has_gl_nv_fragment_shader_barycentric = false,
            .is_vulkan = false,
        };
    }

    struct ShaderTuple {
        std::size_t vs_hash = 0;
        std::size_t gs_hash = 0;
        std::size_t fs_hash = 0;

        GLuint vs = 0;
        GLuint gs = 0;
        GLuint fs = 0;

        bool operator==(const ShaderTuple& rhs) const {
            return std::tie(vs, gs, fs) == std::tie(rhs.vs, rhs.gs, rhs.fs);
        }

        bool operator!=(const ShaderTuple& rhs) const {
            return std::tie(vs, gs, fs) != std::tie(rhs.vs, rhs.gs, rhs.fs);
        }

        std::size_t GetConfigHash() const {
            return Common::ComputeHash64(this, sizeof(std::size_t) * 3);
        }
    };

    static_assert(offsetof(ShaderTuple, vs_hash) == 0, "ShaderTuple layout changed!");
    static_assert(offsetof(ShaderTuple, fs_hash) == sizeof(std::size_t) * 2,
                  "ShaderTuple layout changed!");

    bool separable;
    Pica::Shader::Profile profile{};
    ShaderTuple current;

    ProgrammableVertexShaders programmable_vertex_shaders;
    TrivialVertexShader trivial_vertex_shader;

    FixedGeometryShaders fixed_geometry_shaders;
#ifdef MONO3DS_H36S
    FixedGeometryShaders direct_geometry_shaders{false};
    OGLShaderStage diagnostic_fragment{false};
#endif

    FragmentShaders fragment_shaders;
    std::unordered_map<u64, OGLProgram> program_cache;
#ifdef MONO3DS_H36S
    H36PipelineTrial trial;
    ShaderDumpsMap pending_programs;
    // Key by the actual live stage objects, independent of emulated register hashes.
    std::map<std::array<GLuint, 3>, OGLProgram> linked;
    std::array<GLuint, 3> last_stages{};
    GLuint last_program{};
    std::set<GLenum> binary_formats;
#endif
    OGLPipeline pipeline;
    ShaderDiskCache disk_cache;
#ifdef MONO3DS_H36S
    H36Preparation preparation;
#endif

    Pica::Shader::Generator::ExtraVSConfig CalcExtraConfig(
        const Pica::Shader::Generator::PicaVSConfig& config, bool accurate_mul) {
        auto res = ExtraVSConfig();

        // Enable the geometry-shader only if we are actually doing per-fragment lighting
        // and care about proper quaternions. Otherwise just use standard vertex+fragment shaders.
        const bool use_geometry_shader = !config.state.lighting_disable;

        res.use_clip_planes = profile.has_clip_planes;
        res.use_geometry_shader = use_geometry_shader;
        res.sanitize_mul = accurate_mul;
        res.separable_shader = separable;
        res.load_flags.fill(AttribLoadFlags::Float);

        return res;
    }
};

ShaderProgramManager::ShaderProgramManager(Frontend::EmuWindow& emu_window_, const Driver& driver_,
                                           u64 title_id, bool separable)
    : emu_window{emu_window_}, driver{driver_},
      strict_context_required{emu_window.StrictContextRequired()},
      impl{std::make_unique<Impl>(driver_, title_id, separable)} {}

ShaderProgramManager::~ShaderProgramManager() = default;

#ifdef MONO3DS_H36S
std::optional<bool> ShaderProgramManager::PrepareHybrid(const Pica::RegsInternal& regs,
                                                       Pica::ShaderSetup& setup, bool accurate_mul) {
    auto& queue = impl->preparation;
    if (impl->separable || Settings::values.use_disk_shader_cache || !queue.Start())
        return std::nullopt;
    const GLuint fs = impl->fragment_shaders.FindStage(FSConfig{regs}.Hash());
    if (!fs) return false; // CPU path creates the real fragment stage on first use.
    const PicaVSConfig vs{regs, setup};
    const bool lit = !regs.lighting.disable;
    const u64 v = vs.Hash(), g = lit ? PicaFixedGSConfig{regs}.Hash() : 0;
    for (unsigned i=0; i<queue.count; ++i) {
        auto& e = queue.entries[i];
        if (e.vs != v || e.fs != fs || e.gs != g || e.lighting != lit) continue;
        if (!e.ready || !e.linked) return false;
        if (e.program.handle) {
            const std::array stages{e.vertex, e.geometry, fs};
            auto& dest = impl->linked[stages];
            if (!dest.handle) std::swap(dest.handle, e.program.handle);
            else e.program.Release();
        }
        impl->current.vs = e.vertex;
        impl->current.gs = e.geometry;
        impl->current.vs_hash = v;
        impl->current.gs_hash = g;
        return true;
    }
    if (queue.count == queue.entries.size() || (queue.pending && !queue.pending->ready))
        return false;
    auto& e = queue.entries[queue.count++];
    e.vs = v;
    e.gs = g;
    e.fs = fs;
    e.lighting = lit;
    e.vsource = GLSL::GenerateVertexShader(setup, vs, impl->CalcExtraConfig(vs, accurate_mul));
    if (e.vsource.empty()) return false;
    if (lit) {
        ExtraFixedGSConfig extra{.use_clip_planes = driver.HasClipCullDistance(),
                                .separable_shader = false};
        e.gsource = GLSL::GenerateFixedGeometryShader(PicaFixedGSConfig{regs}, extra);
    }
    for (unsigned i=0; i+1<queue.count; ++i) {
        const auto& old = queue.entries[i];
        if (!old.linked) continue;
        if (old.vsource == e.vsource) e.vertex = old.vertex;
        if (lit && old.gsource == e.gsource) e.geometry = old.geometry;
    }
    queue.Submit(e);
    return false;
}
#endif

bool ShaderProgramManager::UseProgrammableVertexShader(const Pica::RegsInternal& regs,
                                                       Pica::ShaderSetup& setup,
                                                       bool accurate_mul) {

    PicaVSConfig config{regs, setup};
#ifdef MONO3DS_H36S
    // Request the existing VS variant that writes gl_Position and final varyings.
    // This modifies only the shader cache key, never the guest registers.
    if (H36Timing::NoGeometry() && !config.state.lighting_disable) {
        config.state.lighting_disable = true;
        ++H36Timing::paths.no_gs;
    }
#endif
    ExtraVSConfig extra = impl->CalcExtraConfig(config, accurate_mul);

    auto [hash, handle, result] = impl->programmable_vertex_shaders.Get(config, extra, setup);
    if (handle == 0)
        return false;
    impl->current.vs = handle;
    impl->current.vs_hash = hash;

    // Save VS to the disk cache if its a new shader
    if (result && Settings::values.use_disk_shader_cache) {
        auto& disk_cache = impl->disk_cache;
        const auto& program_code = setup.GetProgramCode();
        const auto& swizzle_data = setup.GetSwizzleData();
        ProgramCode new_program_code{program_code.begin(), program_code.end()};
        new_program_code.insert(new_program_code.end(), swizzle_data.begin(), swizzle_data.end());
        const u64 unique_identifier = GetUniqueIdentifier(regs, new_program_code);
        const ShaderDiskCacheRaw raw{unique_identifier, ProgramType::VS, regs,
                                     std::move(new_program_code)};
        disk_cache.SaveRaw(raw);
        disk_cache.SaveDecompiled(unique_identifier, *result, accurate_mul);
    }
    return true;
}

void ShaderProgramManager::UseTrivialVertexShader() {
    impl->current.vs = impl->trivial_vertex_shader.Get();
    impl->current.vs_hash = 0;
}

void ShaderProgramManager::UseFixedGeometryShader(const Pica::RegsInternal& regs) {
    PicaFixedGSConfig gs_config(regs);
    ExtraFixedGSConfig extra{
        .use_clip_planes = driver.HasClipCullDistance(),
        .separable_shader = impl->separable,
    };

#ifdef MONO3DS_H36S
    H36Timing::direct_stage = H36Timing::direct_gs && !impl->separable &&
        !Settings::values.use_disk_shader_cache &&
        gs_config.state.gs_output_attributes_count == gs_config.state.vs_output_attributes_count;
    auto& cache = H36Timing::direct_stage ? impl->direct_geometry_shaders : impl->fixed_geometry_shaders;
    auto [hash, handle, _] = cache.Get(gs_config, extra);
#else
    auto [hash, handle, _] = impl->fixed_geometry_shaders.Get(gs_config, extra);
#endif
    impl->current.gs = handle;
    impl->current.gs_hash = hash;
}

void ShaderProgramManager::UseTrivialGeometryShader() {
    impl->current.gs = 0;
    impl->current.gs_hash = 0;
}

void ShaderProgramManager::UseFragmentShader(const Pica::RegsInternal& regs,
                                             const Pica::Shader::UserConfig& user) {
#ifdef MONO3DS_H36S
    if (H36Timing::Minimal() && !impl->separable && !Settings::values.use_disk_shader_cache) {
        auto& minimal = impl->diagnostic_fragment;
        if (!minimal.GetHandle()) {
            minimal.Create("precision highp float; layout(location=0) out vec4 probe_color;"
                           "void main(){probe_color=vec4(0.25,0.5,0.75,1.0);}", GL_FRAGMENT_SHADER);
        }
        if (minimal.GetHandle()) {
            impl->current.fs = minimal.GetHandle();
            impl->current.fs_hash = 0;
            ++H36Timing::paths.minimal;
            return;
        }
        ++H36Timing::paths.errors;
    }
#endif
    const FSConfig fs_config{regs};
    auto [hash, handle, result] = impl->fragment_shaders.Get(fs_config, user, impl->profile);
    impl->current.fs = handle;
    impl->current.fs_hash = hash;
    // Save FS to the disk cache if its a new shader
    if (result && Settings::values.use_disk_shader_cache) {
        auto& disk_cache = impl->disk_cache;
        u64 unique_identifier = GetUniqueIdentifier(regs, {});
        ShaderDiskCacheRaw raw{unique_identifier, ProgramType::FS, regs, {}};
        disk_cache.SaveRaw(raw);
        disk_cache.SaveDecompiled(unique_identifier, *result, false);
    }
}

void ShaderProgramManager::ApplyTo(OpenGLState& state, bool accurate_mul) {
#ifdef MONO3DS_H36S
    H36Timing::lit_stage = impl->current.gs != 0;
#endif
    if (impl->separable) {
        if (driver.HasBug(DriverBug::ShaderStageChangeFreeze)) {
            glUseProgramStages(
                impl->pipeline.handle,
                GL_VERTEX_SHADER_BIT | GL_GEOMETRY_SHADER_BIT | GL_FRAGMENT_SHADER_BIT, 0);
        }

        glUseProgramStages(impl->pipeline.handle, GL_VERTEX_SHADER_BIT, impl->current.vs);
        glUseProgramStages(impl->pipeline.handle, GL_GEOMETRY_SHADER_BIT, impl->current.gs);
        glUseProgramStages(impl->pipeline.handle, GL_FRAGMENT_SHADER_BIT, impl->current.fs);
        state.draw.shader_program = 0;
        state.draw.program_pipeline = impl->pipeline.handle;
    } else {
#ifdef MONO3DS_H36S
        if (!Settings::values.use_disk_shader_cache) {
            const std::array stages{impl->current.vs, impl->current.gs, impl->current.fs};
            if (impl->trial.Apply(stages,state)) {
                ++H36Timing::times.program_reuse;
                return;
            }
            if (impl->last_program && stages == impl->last_stages) {
                state.draw.shader_program = impl->last_program;
                ++H36Timing::times.program_reuse;
                return;
            }
            auto& program = impl->linked[stages];
            if (!program.handle) {
                H36_TIME(link);
                program.Create(false, stages);
                const auto ms = std::chrono::duration<double, std::milli>(
                    H36Timing::Clock::now() - time_link.start).count();
                std::fprintf(stderr, "[Mono3DS D41] link vs=%u gs=%u fs=%u ms=%.1f\n",
                                 stages[0], stages[1], stages[2], ms);
            } else {
                ++H36Timing::times.program_reuse;
            }
            impl->last_stages = stages;
            impl->last_program = program.handle;
            state.draw.shader_program = program.handle;
            return;
        }
#endif
        const u64 unique_identifier = impl->current.GetConfigHash();
        OGLProgram& cached_program = impl->program_cache[unique_identifier];
#ifdef MONO3DS_H36S
        if (!cached_program.handle && !impl->pending_programs.empty()) {
            auto entry = impl->pending_programs.extract(unique_identifier);
            if (!entry.empty()) {
                H36_TIME(binary);
                auto program = GeneratePrecompiledProgram(entry.mapped(), impl->binary_formats, false);
                std::swap(cached_program.handle, program.handle);
            }
        }
#endif
        if (cached_program.handle == 0) {
            {
                H36_TIME(link);
                cached_program.Create(false,
                                      std::array{impl->current.vs, impl->current.gs, impl->current.fs});
            }
            if (Settings::values.use_disk_shader_cache) {
                H36_TIME(save);
                auto& disk_cache = impl->disk_cache;
                disk_cache.SaveDumpToFile(unique_identifier, cached_program.handle, accurate_mul);
            }
        }
        state.draw.shader_program = cached_program.handle;
    }
}

u64 ShaderProgramManager::GetProgramID() const {
    return impl->disk_cache.GetProgramID();
}

void ShaderProgramManager::LoadDiskCache(const std::atomic_bool& stop_loading,
                                         const VideoCore::DiskResourceLoadCallback& callback,
                                         bool accurate_mul) {
    auto& disk_cache = impl->disk_cache;
    const auto transferable = disk_cache.LoadTransferable();
    if (!transferable) {
        return;
    }
    const auto& raws = *transferable;

    // Load uncompressed precompiled file for non-separable shaders.
    // Precompiled file for separable shaders is compressed.
    auto [decompiled, dumps] = disk_cache.LoadPrecompiled(impl->separable);

    if (stop_loading) {
        return;
    }

    std::set<GLenum> supported_formats = GetSupportedFormats();
#ifdef MONO3DS_H36S
    // GLES uses linked programs. Keep the compact binaries until their first
    // actual use, then release them. A rejected binary falls back to normal linking.
    if (!impl->separable) {
        std::erase_if(dumps, [&](const auto& entry) {
            const auto it = decompiled.find(entry.first);
            return it == decompiled.end() || it->second.sanitize_mul != accurate_mul ||
                   !supported_formats.contains(entry.second.binary_format);
        });
        impl->pending_programs = std::move(dumps);
        impl->binary_formats = std::move(supported_formats);
        LOG_WARNING(Render_OpenGL, "H36S deferred {} cached programs", impl->pending_programs.size());
        return;
    }
#endif

    // Track if precompiled cache was altered during loading to know if we have to serialize the
    // virtual precompiled cache file back to the hard drive
    bool precompiled_cache_altered = false;

    std::mutex mutex;
    std::atomic_bool compilation_failed = false;
    if (callback) {
        callback(VideoCore::LoadCallbackStage::Decompile, 0, raws.size(), "");
    }
    std::vector<std::size_t> load_raws_index;
    // Loads both decompiled and precompiled shaders from the cache. If either one is missing for
    const auto LoadPrecompiledShader = [&](std::size_t begin, std::size_t end,
                                           std::span<const ShaderDiskCacheRaw> raw_cache,
                                           const ShaderDecompiledMap& decompiled_map,
                                           const ShaderDumpsMap& dump_map) {
        for (std::size_t i = begin; i < end; ++i) {
            if (stop_loading || compilation_failed) {
                return;
            }
            const auto& raw{raw_cache[i]};
            const u64 unique_identifier{raw.GetUniqueIdentifier()};

            const u64 calculated_hash =
                GetUniqueIdentifier(raw.GetRawShaderConfig(), raw.GetProgramCode());
            if (unique_identifier != calculated_hash) {
                LOG_ERROR(Render_OpenGL,
                          "Invalid hash in entry={:016x} (obtained hash={:016x}) - removing "
                          "shader cache",
                          raw.GetUniqueIdentifier(), calculated_hash);
                disk_cache.InvalidateAll();
                return;
            }

            const auto dump{dump_map.find(unique_identifier)};
            const auto decomp{decompiled_map.find(unique_identifier)};

            OGLProgram shader;

            if (dump != dump_map.end() && decomp != decompiled_map.end()) {
                // Only load the vertex shader if its sanitize_mul setting matches
                if (raw.GetProgramType() == ProgramType::VS &&
                    decomp->second.sanitize_mul != accurate_mul) {
                    continue;
                }

                // If the shader is dumped, attempt to load it
                shader =
                    GeneratePrecompiledProgram(dump->second, supported_formats, impl->separable);
                if (shader.handle == 0) {
                    // If any shader failed, stop trying to compile, delete the cache, and start
                    // loading from raws
                    compilation_failed = true;
                    return;
                }
                // we have both the binary shader and the decompiled, so inject it into the
                // cache
                if (raw.GetProgramType() == ProgramType::VS) {
                    auto [conf, setup] = BuildVSConfigFromRaw(raw, driver, accurate_mul);
                    std::scoped_lock lock(mutex);
                    impl->programmable_vertex_shaders.Inject(conf, decomp->second.code,
                                                             std::move(shader));
                } else if (raw.GetProgramType() == ProgramType::FS) {
                    // TODO: Support UserConfig in disk shader cache
                    const FSConfig conf(raw.GetRawShaderConfig());
                    std::scoped_lock lock(mutex);
                    impl->fragment_shaders.Inject(conf, std::move(shader));
                } else {
                    // Unsupported shader type got stored somehow so nuke the cache

                    LOG_CRITICAL(Frontend, "failed to load raw ProgramType {}",
                                 raw.GetProgramType());
                    compilation_failed = true;
                    return;
                }
            } else {
                // Since precompiled didn't have the dump, we'll load them in the next phase
                std::scoped_lock lock(mutex);
                load_raws_index.push_back(i);
            }
            if (callback) {
                callback(VideoCore::LoadCallbackStage::Decompile, i, raw_cache.size(), "");
            }
        }
    };

    const auto LoadPrecompiledProgram = [&](const ShaderDecompiledMap& decompiled_map,
                                            const ShaderDumpsMap& dump_map) {
        std::size_t i{0};
        for (const auto& dump : dump_map) {
            if (stop_loading) {
                break;
            }
            const u64 unique_identifier{dump.first};
            const auto decomp{decompiled_map.find(unique_identifier)};

            // Only load the program if its sanitize_mul setting matches
            if (decomp->second.sanitize_mul != accurate_mul) {
                continue;
            }

            // If the shader program is dumped, attempt to load it
            OGLProgram shader =
                GeneratePrecompiledProgram(dump.second, supported_formats, impl->separable);
            if (shader.handle != 0) {
                impl->program_cache.emplace(unique_identifier, std::move(shader));
            } else {
                LOG_ERROR(Frontend, "Failed to link Precompiled program!");
                compilation_failed = true;
                break;
            }
            if (callback) {
                callback(VideoCore::LoadCallbackStage::Decompile, ++i, dump_map.size(), "");
            }
        }
    };

    if (impl->separable) {
        LoadPrecompiledShader(0, raws.size(), raws, decompiled, dumps);
    } else {
        LoadPrecompiledProgram(decompiled, dumps);
    }

    bool load_all_raws = false;
    if (compilation_failed) {
        // Invalidate the precompiled cache if a shader dumped shader was rejected
        impl->program_cache.clear();
        disk_cache.InvalidatePrecompiled();
        dumps.clear();
        precompiled_cache_altered = true;
        load_all_raws = true;
    }
    // TODO(SachinV): Skip loading raws until we implement a proper way to link non-seperable
    // shaders.
    if (!impl->separable) {
        return;
    }

    const std::size_t load_raws_size = load_all_raws ? raws.size() : load_raws_index.size();

    if (callback) {
        callback(VideoCore::LoadCallbackStage::Build, 0, load_raws_size, "Shader");
    }

    compilation_failed = false;

    std::size_t built_shaders = 0; // It doesn't have be atomic since it's used behind a mutex
    const auto LoadRawSepareble = [&](std::size_t begin, std::size_t end,
                                      Frontend::GraphicsContext* context = nullptr) {
        const auto scope = context->Acquire();
        for (std::size_t i = begin; i < end; ++i) {
            if (stop_loading || compilation_failed) {
                return;
            }

            const std::size_t raws_index = load_all_raws ? i : load_raws_index[i];
            const auto& raw{raws[raws_index]};
            const u64 unique_identifier{raw.GetUniqueIdentifier()};

            bool sanitize_mul = false;
            GLuint handle{0};
            std::string code;
            // Otherwise decompile and build the shader at boot and save the result to the
            // precompiled file
            if (raw.GetProgramType() == ProgramType::VS) {
                auto [conf, setup] = BuildVSConfigFromRaw(raw, driver, accurate_mul);
                ExtraVSConfig extra = impl->CalcExtraConfig(conf, accurate_mul);
                code = GLSL::GenerateVertexShader(setup, conf, extra);
                OGLShaderStage stage{impl->separable};
                stage.Create(code.c_str(), GL_VERTEX_SHADER);
                handle = stage.GetHandle();
                sanitize_mul = accurate_mul;
                std::scoped_lock lock(mutex);
                impl->programmable_vertex_shaders.Inject(conf, code, std::move(stage));
            } else if (raw.GetProgramType() == ProgramType::FS) {
                // TODO: Support UserConfig in disk shader cache
                const FSConfig fs_config{raw.GetRawShaderConfig()};
                code = GLSL::GenerateFragmentShader(fs_config, {}, impl->profile);
                OGLShaderStage stage{impl->separable};
                stage.Create(code.c_str(), GL_FRAGMENT_SHADER);
                handle = stage.GetHandle();
                std::scoped_lock lock(mutex);
                impl->fragment_shaders.Inject(fs_config, std::move(stage));
            } else {
                // Unsupported shader type got stored somehow so nuke the cache
                LOG_ERROR(Frontend, "failed to load raw ProgramType {}", raw.GetProgramType());
                compilation_failed = true;
                return;
            }
            if (handle == 0) {
                LOG_ERROR(Frontend, "compilation from raw failed {:x} {:x}",
                          raw.GetProgramCode().at(0), raw.GetProgramCode().at(1));
                compilation_failed = true;
                return;
            }

            std::scoped_lock lock(mutex);
            // If this is a new separable shader, add it the precompiled cache
            if (!code.empty()) {
                disk_cache.SaveDecompiled(unique_identifier, code, sanitize_mul);
                disk_cache.SaveDump(unique_identifier, handle);
                precompiled_cache_altered = true;
            }

            if (callback) {
                callback(VideoCore::LoadCallbackStage::Build, ++built_shaders, load_raws_size,
                         "Shader");
            }
        }
    };

    if (!strict_context_required) {
        const std::size_t num_workers{std::max(1U, std::thread::hardware_concurrency())};
        const std::size_t bucket_size{load_raws_size / num_workers};
        std::vector<std::unique_ptr<Frontend::GraphicsContext>> contexts(num_workers);
        std::vector<std::thread> threads(num_workers);

        emu_window.SaveContext();
        for (std::size_t i = 0; i < num_workers; ++i) {
            const bool is_last_worker = i + 1 == num_workers;
            const std::size_t start{bucket_size * i};
            const std::size_t end{is_last_worker ? load_raws_size : start + bucket_size};

            // On some platforms the shared context has to be created from the GUI thread
            contexts[i] = emu_window.CreateSharedContext();
            // Release the context, so it can be immediately used by the spawned thread
            contexts[i]->DoneCurrent();
            threads[i] = std::thread(LoadRawSepareble, start, end, contexts[i].get());
        }
        for (auto& thread : threads) {
            thread.join();
        }
        emu_window.RestoreContext();
    } else {
        const auto dummy_context{std::make_unique<Frontend::GraphicsContext>()};
        LoadRawSepareble(0, load_raws_size, dummy_context.get());
    }

    if (compilation_failed) {
        disk_cache.InvalidateAll();
    }

    if (precompiled_cache_altered) {
        disk_cache.SaveVirtualPrecompiledFile();
    }
}

} // namespace OpenGL
