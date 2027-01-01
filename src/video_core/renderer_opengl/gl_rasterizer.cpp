// Copyright 2022-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/alignment.h"
#include "common/assert.h"
#include "common/literals.h"
#include "common/logging/log.h"
#include "common/math_util.h"
#include "common/microprofile.h"
#include "core/loader/loader.h"
#include "video_core/pica/pica_core.h"
#include "video_core/renderer_opengl/gl_rasterizer.h"
#include "h36s_timing.h"
#ifdef MONO3DS_H36S
#include <bit>
#include <cstdlib>
#include <memory>
#include "common/hash.h"
#include "video_core/shader/generator/pica_fs_config.h"
#endif
#include "video_core/renderer_opengl/pica_to_gl.h"
#include "video_core/renderer_opengl/renderer_opengl.h"
#include "video_core/shader/generator/shader_gen.h"
#include "video_core/texture/texture_decode.h"

namespace OpenGL {

namespace {

MICROPROFILE_DEFINE(OpenGL_VAO, "OpenGL", "Vertex Array Setup", MP_RGB(255, 128, 0));
MICROPROFILE_DEFINE(OpenGL_VS, "OpenGL", "Vertex Shader Setup", MP_RGB(192, 128, 128));
MICROPROFILE_DEFINE(OpenGL_GS, "OpenGL", "Geometry Shader Setup", MP_RGB(128, 192, 128));
MICROPROFILE_DEFINE(OpenGL_Drawing, "OpenGL", "Drawing", MP_RGB(128, 128, 192));
MICROPROFILE_DEFINE(OpenGL_Display, "OpenGL", "Display", MP_RGB(128, 128, 192));

using VideoCore::SurfaceType;
using namespace Common::Literals;
using namespace Pica::Shader::Generator;

constexpr std::size_t VERTEX_BUFFER_SIZE = 16_MiB;
constexpr std::size_t INDEX_BUFFER_SIZE = 2_MiB;
constexpr std::size_t UNIFORM_BUFFER_SIZE = 8_MiB;
constexpr std::size_t TEXTURE_BUFFER_SIZE = 2_MiB;

#ifdef MONO3DS_H36S
// Keep cold shader combinations on the CPU. Promote at most one sustained
// workload per observation window, without changing the shader cache keys.
struct HybridRouting {
    struct Key {
        std::size_t vs{}, fs{};
        bool operator==(const Key&) const = default;
    };
    struct Candidate {
        Key key{};
        u64 inputs{};
        unsigned frames{}, last_frame{};
    };
    std::array<Candidate, 128> candidates{};
    // Retain already paid-for combinations when revisiting a scene. Only
    // combinations actually used in this window occupy its promotion budget.
    // Bound lifetime growth too: the driver retains linked programs.
    std::array<Key, 16> selected{};
    unsigned used_mask{};
    unsigned count{}, frame{1};
    bool active{}, enabled{};

    bool UseGpu(const Pica::RegsInternal& regs, Pica::ShaderSetup& setup) {
        const u32 n = regs.pipeline.num_vertices;
        if (n < 128)
            return false;
        const Key key{PicaVSConfig{regs, setup}.Hash(), Pica::Shader::FSConfig{regs}.Hash()};
        active = true;
        for (unsigned i = 0; i < count; ++i) {
            if (selected[i] == key) {
                used_mask |= 1u << i;
                return true;
            }
        }
        if (n < 256 || count == selected.size())
            return false;
        const auto start = (key.vs ^ key.fs) % candidates.size();
        for (unsigned i = 0; i < 4; ++i) {
            auto& c = candidates[(start + i) % candidates.size()];
            if (c.inputs && c.key != key)
                continue;
            c.key = key;
            c.inputs += n;
            if (c.last_frame != frame) {
                c.last_frame = frame;
                ++c.frames;
            }
            break;
        }
        return false;
    }
    void EndFrame() {
        if (!active)
            return;
        active = false;
        if (++frame <= 12)
            return;
        const unsigned used = std::popcount(used_mask);
        const Candidate* best = nullptr;
        bool warm = false;
        for (const auto& c : candidates) {
            if (c.frames < 8 || c.inputs < 48000 || c.last_frame < 11)
                continue;
            // Prefer vertex stages that have already been compiled. A new
            // fragment pairing may still require a driver link.
            bool known = false;
            for (unsigned i = 0; i < count; ++i)
                known |= selected[i].vs == c.key.vs;
            if (!best || (known && !warm) || (known == warm && c.inputs > best->inputs)) {
                best = &c;
                warm = known;
            }
        }
        if (best && used < 6 && count < selected.size()) {
            selected[count++] = best->key;
            std::fprintf(stderr, "[Mono3DS D41] GPU promotion %u: %llu inputs in %u frames active=%u known_vs=%d\n",
                         count, static_cast<unsigned long long>(best->inputs), best->frames,
                         used, int(warm));
        }
        H36Timing::times.routing_active = used;
        H36Timing::times.routing_known = count;
        ++H36Timing::times.routing_windows;
        used_mask = 0;
        frame = 1;
        candidates.fill({});
    }
};
thread_local HybridRouting hybrid;

// Index data often repeats for UI quads. Compare the bytes, never just the
// guest address. Offsets remain valid only until the stream wraps or grows.
// H36S: CPU snapshots for repeated meshes, separate from small UI buffers.
// Offsets are valid only within one generation of the corresponding stream.
template <size_t Limit, size_t Slots>
struct MeshHistory {
    struct Entry {
        const u8* source{};
        size_t length{};
        GLintptr offset{};
        uint64_t age{};
    };
    static_assert(Slots % 4 == 0);
    uint64_t tick{};
    std::array<Entry, Slots> entries{};
    std::unique_ptr<u8[]> bytes;
    void Reset() {
        if (!bytes) bytes.reset(new (std::nothrow) u8[Limit * Slots]);
        entries.fill({});
        tick = 0;
    }
    static size_t Slot(const u8* ptr, size_t n) {
        const auto p = reinterpret_cast<uintptr_t>(ptr);
        return ((p >> 4) ^ (p >> 11) ^ (p >> 18) ^ (n >> 2)) % Slots;
    }
    bool Lookup(const u8* ptr, size_t n, GLintptr& offset) {
        if (!bytes || !n) return false;
        auto& t = H36Timing::times;
        if (n > Limit) {
            ++t.mesh_oversize;
            return false;
        }
        const auto home = Slot(ptr, n);
        for (size_t way = 0; way < 4; ++way) {
            const auto i = home ^ way;
            auto& e = entries[i];
            if (e.source != ptr || e.length != n) continue;
            if (std::memcmp(bytes.get() + i * Limit, ptr, n) != 0) {
                ++t.mesh_changed;
                return false;
            }
            e.age = ++tick;
            offset = e.offset;
            if (way) ++t.mesh_alt;
            return true;
        }
        return false;
    }
    const u8* Save(const u8* ptr, size_t n, GLintptr offset) {
        if (!bytes || !n || n > Limit) return ptr;
        const auto home = Slot(ptr, n);
        auto i = home;
        for (size_t way = 0; way < 4; ++way) {
            const auto j = home ^ way;
            const auto& e = entries[j];
            if (e.source == ptr && e.length == n) {
                i = j;
                break;
            }
            if (e.age < entries[i].age) i = j;
        }
        const auto& old = entries[i];
        if (old.age && (old.source != ptr || old.length != n)) ++H36Timing::times.mesh_evict;
        auto* dst = bytes.get() + i * Limit;
        std::memcpy(dst, ptr, n);
        entries[i] = {ptr, n, offset, ++tick};
        return dst;
    }
};
struct RecentIndices {
    MeshHistory<8192,128> meshes;
    const OGLStreamBuffer* owner{};
    struct Entry {
        std::array<u8, 256> bytes;
        std::size_t size{};
        GLintptr offset{};
    };
    std::array<Entry, 8> entries{};
    unsigned next{};
    void Reset(const OGLStreamBuffer* stream) {
        meshes.Reset();
        owner = stream;
        next = 0;
        for (auto& item : entries)
            item.size = 0;
    }
};
thread_local RecentIndices recent_indices;

// Keep CPU snapshots, never read back a write-only GPU mapping. A stream wrap
// discards every previous vertex offset, including on the software vertex path.
struct GeometryHistory {
    MeshHistory<32768,64> meshes;
    bool written{};
    struct Entry {
        std::array<u8, 4096> bytes;
        PAddr address{};
        u32 size{};
        GLintptr offset{};
    };
    std::array<Entry, 64> entries;
    void Clear() {
        meshes.Reset();
        for (auto& e : entries)
            e.size = 0;
    }
    GLintptr Upload(PAddr addr, const u8* src, u32 size, u8* dst, GLintptr offset) {
        auto& t = H36Timing::times;
        auto& e = entries[((addr >> 4) ^ (addr >> 12) ^ size) % entries.size()];
        if (size && size <= e.bytes.size()) {
            ++t.geometry_checks;
            if (e.size == size && e.address == addr && !std::memcmp(e.bytes.data(), src, size)) {
                ++t.geometry_hits;
                t.geometry_bytes += size;
                return e.offset;
            }
            std::memcpy(e.bytes.data(), src, size);
            e.address = addr;
            e.size = size;
            e.offset = offset;
        } else {
            ++t.geometry_large;
            GLintptr reused{};
            if (meshes.Lookup(src,size,reused)) {
                ++t.mesh_hits;
                t.geometry_bytes += size;
                return reused;
            }
            src = meshes.Save(src,size,offset);
        }
        written = true;
        std::memcpy(dst, src, size);
        return offset;
    }
};
thread_local GeometryHistory geometry_history;

// glVertexAttribPointer stores this tuple (including the VBO) in the HW VAO.
// Defaults are context state, so continue to set those on every draw.
struct AttributeBinding {
    GLuint buffer{};
    GLint size{};
    GLenum type{};
    GLsizei stride{};
    GLintptr offset{};
    bool operator==(const AttributeBinding&) const = default;
};
thread_local std::array<AttributeBinding, 16> hw_bindings;
struct StreamBinding {
    GLuint buffer{};
    GLsizei stride{};
    GLintptr offset{};
    bool operator==(const StreamBinding&) const = default;
};
thread_local std::array<StreamBinding, 12> hw_streams;
thread_local bool separate_bindings{};

// Each slot describes the table currently bound by its corresponding FS offset.
// On wrap the renderer re-uploads ALL tables, including ones filtered below.
struct TableSnapshot {
    std::array<u8, 1024> bytes;
    bool valid{};
    bool Same(const auto& table, unsigned& category) {
        static_assert(sizeof(table) <= 1024);
        auto& t = H36Timing::times;
        ++t.table_checks;
        if (valid && !std::memcmp(bytes.data(), &table, sizeof(table))) {
            ++category;
            ++t.table_hits;
            t.table_bytes += sizeof(table);
            return true;
        }
        std::memcpy(bytes.data(), &table, sizeof(table));
        valid = true;
        return false;
    }
};
thread_local std::array<TableSnapshot, 24> lighting_history;
thread_local TableSnapshot fog_history;
thread_local std::array<TableSnapshot, 5> proc_history;

// The stream is append-only until Map reports a wrap. Only reuse ranges after
// comparing every byte of the requested block, including the current LUT offsets.
template <typename Block>
struct RecentBlocks {
    struct Entry {
        std::array<u8, sizeof(Block)> bytes;
        GLintptr offset;
    };
    std::array<Entry, 12> entries{};
    unsigned count{}, next{};
    // Only spill evictions. A collision can cost a hit but cannot bind wrong data.
    static constexpr unsigned slots = 1024;
    std::unique_ptr<Entry[]> history;
    std::array<bool, slots> valid{};
    void Clear() {
        if (!history && std::getenv("MONO3DS_D13_CACHE"))
            history.reset(new (std::nothrow) Entry[slots]);
        valid.fill(false);
        count = next = 0;
    }

    bool Bind(GLuint buffer, GLuint slot, const Block& block) const {
        for (unsigned i = 0; i < count; ++i) {
            const auto& entry = entries[i];
            if (std::memcmp(entry.bytes.data(), &block, sizeof(Block)) == 0) {
                glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer, entry.offset, sizeof(Block));
                ++H36Timing::times.uniform_hits;
                return true;
            }
        }
        if (history) {
            const auto key = Common::ComputeHash64(&block, sizeof(Block)) % slots;
            if (valid[key] && std::memcmp(history[key].bytes.data(), &block, sizeof(Block)) == 0) {
                glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer, history[key].offset, sizeof(Block));
                ++H36Timing::times.uniform_hits;
                ++H36Timing::times.history_hits;
                return true;
            }
        }
        return false;
    }
    void Remember(const Block& block, GLintptr offset) {
        auto& entry = entries[next];
        if (history && count == entries.size()) {
            const auto key = Common::ComputeHash64(entry.bytes.data(), sizeof(Block)) % slots;
            history[key] = entry;
            valid[key] = true;
        }
        std::memcpy(entry.bytes.data(), &block, sizeof(Block));
        entry.offset = offset;
        next = (next + 1) % entries.size();
        if (count < entries.size())
            ++count;
    }
};
struct RecentUniforms {
    const OGLStreamBuffer* owner{};
    RecentBlocks<VSUniformData> vs;
    RecentBlocks<FSUniformData> fs;
    RecentBlocks<VSPicaUniformData> pica;
    void Reset(const OGLStreamBuffer* stream) {
        owner = stream;
        vs.Clear();
        fs.Clear();
        pica.Clear();
    }
};
thread_local RecentUniforms recent_uniforms;
#endif

GLenum MakePrimitiveMode(Pica::PipelineRegs::TriangleTopology topology) {
    switch (topology) {
    case Pica::PipelineRegs::TriangleTopology::Shader:
    case Pica::PipelineRegs::TriangleTopology::List:
        return GL_TRIANGLES;
    case Pica::PipelineRegs::TriangleTopology::Fan:
        return GL_TRIANGLE_FAN;
    case Pica::PipelineRegs::TriangleTopology::Strip:
        return GL_TRIANGLE_STRIP;
    default:
        UNREACHABLE();
    }
    return GL_TRIANGLES;
}

GLenum MakeAttributeType(Pica::PipelineRegs::VertexAttributeFormat format) {
    switch (format) {
    case Pica::PipelineRegs::VertexAttributeFormat::BYTE:
        return GL_BYTE;
    case Pica::PipelineRegs::VertexAttributeFormat::UBYTE:
        return GL_UNSIGNED_BYTE;
    case Pica::PipelineRegs::VertexAttributeFormat::SHORT:
        return GL_SHORT;
    case Pica::PipelineRegs::VertexAttributeFormat::FLOAT:
        return GL_FLOAT;
    }
    return GL_UNSIGNED_BYTE;
}

[[nodiscard]] GLsizeiptr TextureBufferSize(const Driver& driver, bool is_lf) {
    // Use the smallest texel size from the texel views
    // which corresponds to GL_RG32F
    GLint max_texel_buffer_size;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &max_texel_buffer_size);
    GLsizeiptr candidate = std::min<GLsizeiptr>(max_texel_buffer_size * 8ULL, TEXTURE_BUFFER_SIZE);

    if (driver.HasBug(DriverBug::SlowTextureBufferWithBigSize) && !is_lf) {
        constexpr GLsizeiptr FIXUP_TEXTURE_BUFFER_SIZE = static_cast<GLsizeiptr>(1 << 14); // 16384
        return FIXUP_TEXTURE_BUFFER_SIZE;
    }

    return candidate;
}

} // Anonymous namespace

RasterizerOpenGL::RasterizerOpenGL(Memory::MemorySystem& memory, Pica::PicaCore& pica,
                                   VideoCore::CustomTexManager& custom_tex_manager,
                                   VideoCore::RendererBase& renderer, Driver& driver_)
    : VideoCore::RasterizerAccelerated{memory, pica}, driver{driver_},
      render_window{renderer.GetRenderWindow()}, runtime{driver, renderer},
      res_cache{memory, custom_tex_manager, runtime, regs, renderer},
      vertex_buffer{driver, GL_ARRAY_BUFFER, VERTEX_BUFFER_SIZE},
      uniform_buffer{driver, GL_UNIFORM_BUFFER, UNIFORM_BUFFER_SIZE},
      index_buffer{driver, GL_ELEMENT_ARRAY_BUFFER, INDEX_BUFFER_SIZE},
      texture_buffer{driver, GL_TEXTURE_BUFFER, TextureBufferSize(driver, false)},
      texture_lf_buffer{driver, GL_TEXTURE_BUFFER, TextureBufferSize(driver, true)} {
#ifdef MONO3DS_H36S
    recent_indices.Reset(&index_buffer);
    recent_uniforms.Reset(&uniform_buffer);
    hw_bindings.fill({});
    hybrid = {};
    hybrid.enabled = std::getenv("MONO3DS_HYBRID") != nullptr;
    hw_streams.fill({});
    separate_bindings = GLAD_GL_ES_VERSION_3_1 && glBindVertexBuffer &&
                        glVertexAttribBinding && glVertexAttribFormat;
    geometry_history.Clear();
    for (auto& item : lighting_history)
        item.valid = false;
    for (auto& item : proc_history)
        item.valid = false;
    fog_history.valid = false;
#endif

    // Clipping plane 0 is always enabled for PICA fixed clip plane z <= 0
    state.clip_distance[0] = true;

    // Generate VAO
    sw_vao.Create();
    hw_vao.Create();

    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniform_buffer_alignment);
    uniform_size_aligned_vs_pica =
        Common::AlignUp<std::size_t>(sizeof(VSPicaUniformData), uniform_buffer_alignment);
    uniform_size_aligned_vs =
        Common::AlignUp<std::size_t>(sizeof(VSUniformData), uniform_buffer_alignment);
    uniform_size_aligned_fs =
        Common::AlignUp<std::size_t>(sizeof(FSUniformData), uniform_buffer_alignment);

    // Set vertex attributes for software shader path
    state.draw.vertex_array = sw_vao.handle;
    state.draw.vertex_buffer = vertex_buffer.GetHandle();
    state.Apply();

    glVertexAttribPointer(ATTRIBUTE_POSITION, 4, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, position));
    glEnableVertexAttribArray(ATTRIBUTE_POSITION);

    glVertexAttribPointer(ATTRIBUTE_COLOR, 4, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, color));
    glEnableVertexAttribArray(ATTRIBUTE_COLOR);

    glVertexAttribPointer(ATTRIBUTE_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, tex_coord0));
    glVertexAttribPointer(ATTRIBUTE_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, tex_coord1));
    glVertexAttribPointer(ATTRIBUTE_TEXCOORD2, 2, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, tex_coord2));
    glEnableVertexAttribArray(ATTRIBUTE_TEXCOORD0);
    glEnableVertexAttribArray(ATTRIBUTE_TEXCOORD1);
    glEnableVertexAttribArray(ATTRIBUTE_TEXCOORD2);

    glVertexAttribPointer(ATTRIBUTE_TEXCOORD0_W, 1, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, tex_coord0_w));
    glEnableVertexAttribArray(ATTRIBUTE_TEXCOORD0_W);

    glVertexAttribPointer(ATTRIBUTE_NORMQUAT, 4, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, normquat));
    glEnableVertexAttribArray(ATTRIBUTE_NORMQUAT);

    glVertexAttribPointer(ATTRIBUTE_VIEW, 3, GL_FLOAT, GL_FALSE, sizeof(HardwareVertex),
                          (GLvoid*)offsetof(HardwareVertex, view));
    glEnableVertexAttribArray(ATTRIBUTE_VIEW);

    // Allocate and bind texture buffer lut textures
    texture_buffer_lut_lf.Create();
    texture_buffer_lut_rg.Create();
    texture_buffer_lut_rgba.Create();
    state.texture_buffer_lut_lf.texture_buffer = texture_buffer_lut_lf.handle;
    state.texture_buffer_lut_rg.texture_buffer = texture_buffer_lut_rg.handle;
    state.texture_buffer_lut_rgba.texture_buffer = texture_buffer_lut_rgba.handle;
    state.Apply();
    glActiveTexture(TextureUnits::TextureBufferLUT_LF.Enum());
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RG32F, texture_lf_buffer.GetHandle());
    glActiveTexture(TextureUnits::TextureBufferLUT_RG.Enum());
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RG32F, texture_buffer.GetHandle());
    glActiveTexture(TextureUnits::TextureBufferLUT_RGBA.Enum());
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, texture_buffer.GetHandle());

    // Bind index buffer for hardware shader path
    state.draw.vertex_array = hw_vao.handle;
    state.Apply();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_buffer.GetHandle());

    glEnable(GL_BLEND);

    glEnable(GL_MULTISAMPLE);
    glEnable(GL_SAMPLE_SHADING);
    glMinSampleShading(1.0f);
}

RasterizerOpenGL::~RasterizerOpenGL() = default;

void RasterizerOpenGL::TickFrame() {
#ifdef MONO3DS_H36S
    if (hybrid.enabled)
        hybrid.EndFrame();
#endif
    res_cache.TickFrame();
}

void RasterizerOpenGL::LoadDefaultDiskResources(
    const std::atomic_bool& stop_loading, const VideoCore::DiskResourceLoadCallback& callback) {
    // First element in vector is the default one and cannot be removed.
    u64 program_id;
    if (Core::System::GetInstance().GetAppLoader().ReadProgramId(program_id) !=
        Loader::ResultStatus::Success) {
        program_id = 0;
    }

    shader_managers.clear();
    curr_shader_manager = shader_managers.emplace_back(std::make_shared<ShaderProgramManager>(
        render_window, driver, program_id, !driver.IsOpenGLES()));

    curr_shader_manager->LoadDiskCache(stop_loading, callback, accurate_mul);
}

void RasterizerOpenGL::SwitchDiskResources(u64 title_id) {
    // NOTE: curr_shader_manager can be null if emulation restarted without calling
    // LoadDefaultDiskResources

    // Check if the current manager is for the specified TID.
    if (curr_shader_manager && curr_shader_manager->GetProgramID() == title_id) {
        return;
    }

    // Search for an existing manager
    size_t new_pos = 0;
    for (new_pos = 0; new_pos < shader_managers.size(); new_pos++) {
        if (shader_managers[new_pos]->GetProgramID() == title_id) {
            break;
        }
    }
    // Manager does not exist, create it and append to the end
    if (new_pos >= shader_managers.size()) {
        new_pos = shader_managers.size();
        auto& new_manager = shader_managers.emplace_back(std::make_shared<ShaderProgramManager>(
            render_window, driver, title_id, !driver.IsOpenGLES()));

        if (switch_disk_resources_callback) {
            switch_disk_resources_callback(VideoCore::LoadCallbackStage::Prepare, 0, 0, "");
        }

        std::atomic_bool stop_loading;
        new_manager->LoadDiskCache(stop_loading, switch_disk_resources_callback, accurate_mul);

        if (switch_disk_resources_callback) {
            switch_disk_resources_callback(VideoCore::LoadCallbackStage::Complete, 0, 0, "");
        }
    }

    auto is_applet = [](u64 tid) {
        constexpr u32 APPLET_TID_HIGH = 0x00040030;
        return static_cast<u32>(tid >> 32) == APPLET_TID_HIGH;
    };

    bool prev_applet = curr_shader_manager ? is_applet(curr_shader_manager->GetProgramID()) : false;
    bool new_applet = is_applet(shader_managers[new_pos]->GetProgramID());
    curr_shader_manager = shader_managers[new_pos];

    if (prev_applet) {
        // If we came from an applet, clean up all other applets
        for (auto it = shader_managers.begin(); it != shader_managers.end();) {
            if (it == shader_managers.begin() || *it == curr_shader_manager ||
                !is_applet((*it)->GetProgramID())) {
                it++;
                continue;
            }
            it = shader_managers.erase(it);
        }
    }
    if (!new_applet) {
        // If we are going into a non-applet, clean up everything
        for (auto it = shader_managers.begin(); it != shader_managers.end();) {
            if (it == shader_managers.begin() || *it == curr_shader_manager) {
                it++;
                continue;
            }
            it = shader_managers.erase(it);
        }
    }
}

void RasterizerOpenGL::SyncDrawState() {
    SyncDrawUniforms();

    // SyncClipEnabled();
    state.clip_distance[1] = regs.rasterizer.clip_enable != 0;
    // SyncCullMode();
    state.cull.enabled = regs.rasterizer.cull_mode != Pica::RasterizerRegs::CullMode::KeepAll &&
                         regs.rasterizer.cull_mode != Pica::RasterizerRegs::CullMode::KeepAll2;
    if (state.cull.enabled) {
        state.cull.front_face =
            regs.rasterizer.cull_mode == Pica::RasterizerRegs::CullMode::KeepClockWise ? GL_CW
                                                                                       : GL_CCW;
    }
    // If the framebuffer is flipped, vertex shader flips vertex y, so invert culling
    const bool is_flipped = regs.framebuffer.framebuffer.IsFlipped();
    state.cull.mode = is_flipped && state.cull.enabled ? GL_FRONT : GL_BACK;
    // SyncBlendEnabled();
    state.blend.enabled = (regs.framebuffer.output_merger.alphablend_enable == 1);
    // SyncBlendFuncs();
    const bool has_minmax_factor = driver.HasBlendMinMaxFactor();
    state.blend.rgb_equation = PicaToGL::BlendEquation(
        regs.framebuffer.output_merger.alpha_blending.blend_equation_rgb, has_minmax_factor);
    state.blend.a_equation = PicaToGL::BlendEquation(
        regs.framebuffer.output_merger.alpha_blending.blend_equation_a, has_minmax_factor);
    state.blend.src_rgb_func =
        PicaToGL::BlendFunc(regs.framebuffer.output_merger.alpha_blending.factor_source_rgb);
    state.blend.dst_rgb_func =
        PicaToGL::BlendFunc(regs.framebuffer.output_merger.alpha_blending.factor_dest_rgb);
    state.blend.src_a_func =
        PicaToGL::BlendFunc(regs.framebuffer.output_merger.alpha_blending.factor_source_a);
    state.blend.dst_a_func =
        PicaToGL::BlendFunc(regs.framebuffer.output_merger.alpha_blending.factor_dest_a);
    if (!has_minmax_factor) {
        // Blending with min/max equations is emulated in the fragment shader so
        // configure blending to not modify the incoming fragment color.
        emulate_minmax_blend = false;
        if (state.EmulateColorBlend()) {
            emulate_minmax_blend = true;
            state.blend.rgb_equation = GL_FUNC_ADD;
            state.blend.src_rgb_func = GL_ONE;
            state.blend.dst_rgb_func = GL_ZERO;
        }
        if (state.EmulateAlphaBlend()) {
            emulate_minmax_blend = true;
            state.blend.a_equation = GL_FUNC_ADD;
            state.blend.src_a_func = GL_ONE;
            state.blend.dst_a_func = GL_ZERO;
        }
    }
    // SyncBlendColor();
    const auto blend_color = PicaToGL::ColorRGBA8(regs.framebuffer.output_merger.blend_const.raw);
    state.blend.color.red = blend_color[0];
    state.blend.color.green = blend_color[1];
    state.blend.color.blue = blend_color[2];
    state.blend.color.alpha = blend_color[3];
    // SyncLogicOp();
    // SyncColorWriteMask();
    state.logic_op = PicaToGL::LogicOp(regs.framebuffer.output_merger.logic_op);
    if (driver.IsOpenGLES() && !regs.framebuffer.output_merger.alphablend_enable &&
        regs.framebuffer.output_merger.logic_op == Pica::FramebufferRegs::LogicOp::NoOp) {
        // Color output is disabled by logic operation. We use color write mask to skip
        // color but allow depth write.
        state.color_mask = {};
    } else {
        auto is_color_write_enabled = [&](u32 value) {
            return (regs.framebuffer.framebuffer.allow_color_write != 0 && value != 0) ? GL_TRUE
                                                                                       : GL_FALSE;
        };
        state.color_mask.red_enabled =
            is_color_write_enabled(regs.framebuffer.output_merger.red_enable);
        state.color_mask.green_enabled =
            is_color_write_enabled(regs.framebuffer.output_merger.green_enable);
        state.color_mask.blue_enabled =
            is_color_write_enabled(regs.framebuffer.output_merger.blue_enable);
        state.color_mask.alpha_enabled =
            is_color_write_enabled(regs.framebuffer.output_merger.alpha_enable);
    }
    // SyncStencilTest();
    state.stencil.test_enabled =
        regs.framebuffer.output_merger.stencil_test.enable &&
        regs.framebuffer.framebuffer.depth_format == Pica::FramebufferRegs::DepthFormat::D24S8;
    state.stencil.test_func =
        PicaToGL::CompareFunc(regs.framebuffer.output_merger.stencil_test.func);
    state.stencil.test_ref = regs.framebuffer.output_merger.stencil_test.reference_value;
    state.stencil.test_mask = regs.framebuffer.output_merger.stencil_test.input_mask;
    state.stencil.action_stencil_fail =
        PicaToGL::StencilOp(regs.framebuffer.output_merger.stencil_test.action_stencil_fail);
    state.stencil.action_depth_fail =
        PicaToGL::StencilOp(regs.framebuffer.output_merger.stencil_test.action_depth_fail);
    state.stencil.action_depth_pass =
        PicaToGL::StencilOp(regs.framebuffer.output_merger.stencil_test.action_depth_pass);
    // SyncDepthTest();
    state.depth.test_enabled = regs.framebuffer.output_merger.depth_test_enable == 1 ||
                               regs.framebuffer.output_merger.depth_write_enable == 1;
    state.depth.test_func =
        regs.framebuffer.output_merger.depth_test_enable == 1
            ? PicaToGL::CompareFunc(regs.framebuffer.output_merger.depth_test_func)
            : GL_ALWAYS;
    // SyncStencilWriteMask();
    state.stencil.write_mask =
        (regs.framebuffer.framebuffer.allow_depth_stencil_write != 0)
            ? static_cast<GLuint>(regs.framebuffer.output_merger.stencil_test.write_mask)
            : 0;
    // SyncDepthWriteMask();
    state.depth.write_mask = (regs.framebuffer.framebuffer.allow_depth_stencil_write != 0 &&
                              regs.framebuffer.output_merger.depth_write_enable)
                                 ? GL_TRUE
                                 : GL_FALSE;
}

void RasterizerOpenGL::SetupVertexArray(u8* array_ptr, GLintptr buffer_offset,
                                        GLuint vs_input_index_min, GLuint vs_input_index_max) {
    MICROPROFILE_SCOPE(OpenGL_VAO);
    const auto& vertex_attributes = regs.pipeline.vertex_attributes;
    PAddr base_address = vertex_attributes.GetPhysicalBaseAddress();

    state.draw.vertex_array = hw_vao.handle;
    state.draw.vertex_buffer = vertex_buffer.GetHandle();
    state.Apply();

    std::array<bool, 16> enable_attributes{};

    for (const auto& loader : vertex_attributes.attribute_loaders) {
        if (loader.component_count == 0 || loader.byte_count == 0) {
            continue;
        }

        const PAddr data_addr =
            base_address + loader.data_offset + (vs_input_index_min * loader.byte_count);
        const u32 vertex_num = vs_input_index_max - vs_input_index_min + 1;
        const u32 data_size = loader.byte_count * vertex_num;
        GLintptr attribute_base = buffer_offset;
#ifdef MONO3DS_H36S
        res_cache.FlushRegion(data_addr, data_size);
        attribute_base = geometry_history.Upload(data_addr, memory.GetPhysicalPointer(data_addr),
                                                 data_size, array_ptr, buffer_offset);
        const GLuint slot = static_cast<GLuint>(&loader - vertex_attributes.attribute_loaders);
        if (separate_bindings) {
            const StreamBinding stream{state.draw.vertex_buffer,
                                       static_cast<GLsizei>(loader.byte_count), attribute_base};
            if (hw_streams[slot] != stream) {
                glBindVertexBuffer(slot, stream.buffer, stream.offset, stream.stride);
                hw_streams[slot] = stream;
                ++H36Timing::times.stream_binds;
            }
        }
#endif
        u32 offset = 0;
        for (u32 comp = 0; comp < loader.component_count && comp < 12; ++comp) {
            u32 attribute_index = loader.GetComponent(comp);
            if (attribute_index < 12) {
                if (vertex_attributes.GetNumElements(attribute_index) != 0) {
                    offset = Common::AlignUp(
                        offset, vertex_attributes.GetElementSizeInBytes(attribute_index));

                    u32 input_reg = regs.vs.GetRegisterForAttribute(attribute_index);
                    GLint size = vertex_attributes.GetNumElements(attribute_index);
                    GLenum type = MakeAttributeType(vertex_attributes.GetFormat(attribute_index));
                    GLsizei stride = loader.byte_count;
#ifdef MONO3DS_H36S
                    // A loader's interleaved attributes all follow one moving base.
                    // Keep format and relative offset fixed across stream uploads.
                    const AttributeBinding binding = separate_bindings
                        ? AttributeBinding{slot, size, type, 0, offset}
                        : AttributeBinding{state.draw.vertex_buffer, size, type, stride,
                                           attribute_base + offset};
                    auto& t = H36Timing::times;
                    ++t.attribute_requests;
                    if (hw_bindings[input_reg] == binding) {
                        ++t.attribute_skips;
                    } else if (separate_bindings) {
                        auto& prev = hw_bindings[input_reg];
                        if (!prev.type || prev.buffer != slot) {
                            glVertexAttribBinding(input_reg, slot);
                            ++t.slot_binds;
                        }
                        if (prev.type != type || prev.size != size || prev.offset != offset) {
                            glVertexAttribFormat(input_reg, size, type, GL_FALSE, offset);
                            ++t.format_changes;
                        }
                        prev = binding;
                    } else {
                        hw_bindings[input_reg] = binding;
#endif
                        glVertexAttribPointer(input_reg, size, type, GL_FALSE, stride,
                                              reinterpret_cast<GLvoid*>(attribute_base + offset));
#ifdef MONO3DS_H36S
                    }
#endif
                    enable_attributes[input_reg] = true;

                    offset += vertex_attributes.GetStride(attribute_index);
                }
            } else {
                // Attribute ids 12, 13, 14 and 15 signify 4, 8, 12 and 16-byte paddings,
                // respectively
                offset = Common::AlignUp(offset, 4);
                offset += (attribute_index - 11) * 4;
            }
        }

#ifndef MONO3DS_H36S
        res_cache.FlushRegion(data_addr, data_size);
        std::memcpy(array_ptr, memory.GetPhysicalPointer(data_addr), data_size);
#endif

        array_ptr += data_size;
        buffer_offset += data_size;
    }

    for (std::size_t i = 0; i < enable_attributes.size(); ++i) {
        if (enable_attributes[i] != hw_vao_enabled_attributes[i]) {
            if (enable_attributes[i]) {
                glEnableVertexAttribArray(static_cast<GLuint>(i));
            } else {
                glDisableVertexAttribArray(static_cast<GLuint>(i));
            }
            hw_vao_enabled_attributes[i] = enable_attributes[i];
        }

        if (vertex_attributes.IsDefaultAttribute(i)) {
            const u32 reg = regs.vs.GetRegisterForAttribute(i);
            if (!enable_attributes[reg]) {
                const auto& attr = pica.input_default_attributes[i];
                glVertexAttrib4f(reg, attr.x.ToFloat32(), attr.y.ToFloat32(), attr.z.ToFloat32(),
                                 attr.w.ToFloat32());
            }
        }
    }
}

bool RasterizerOpenGL::SetupVertexShader() {
    MICROPROFILE_SCOPE(OpenGL_VS);
    return curr_shader_manager->UseProgrammableVertexShader(regs, pica.vs_setup, accurate_mul);
}

bool RasterizerOpenGL::SetupGeometryShader() {
    MICROPROFILE_SCOPE(OpenGL_GS);

    if (regs.pipeline.use_gs != Pica::PipelineRegs::UseGS::No) {
        LOG_ERROR(Render_OpenGL, "Accelerate draw doesn't support geometry shader");
        return false;
    }

    // Enable the quaternion fix-up geometry-shader only if we are actually doing per-fragment
    // lighting and care about proper quaternions. Otherwise just use standard vertex+fragment
    // shaders
#ifdef MONO3DS_H36S
    if (H36Timing::NoGeometry()) {
        curr_shader_manager->UseTrivialGeometryShader();
        return true;
    }
#endif
    if (regs.lighting.disable) {
        curr_shader_manager->UseTrivialGeometryShader();
    } else {
        curr_shader_manager->UseFixedGeometryShader(regs);
    }

    return true;
}

bool RasterizerOpenGL::AccelerateDrawBatch(bool is_indexed) {
#ifdef MONO3DS_H36S
    if (hybrid.enabled && !hybrid.UseGpu(regs, pica.vs_setup))
        return false;
#endif
    if (regs.pipeline.use_gs != Pica::PipelineRegs::UseGS::No) {
        if (regs.pipeline.gs_config.mode != Pica::PipelineRegs::GSMode::Point) {
            return false;
        }
        if (regs.pipeline.triangle_topology != Pica::PipelineRegs::TriangleTopology::Shader) {
            return false;
        }
    }

    {
        H36_TIME(stage_setup);
#ifdef MONO3DS_H36S
        static const bool background = std::getenv("MONO3DS_ASYNC_TEST") != nullptr;
        const auto prepared = background && hybrid.enabled && regs.pipeline.use_gs == Pica::PipelineRegs::UseGS::No
            ? curr_shader_manager->PrepareHybrid(regs, pica.vs_setup, accurate_mul) : std::nullopt;
        if (prepared ? !*prepared : (!SetupVertexShader() || !SetupGeometryShader()))
#else
        if (!SetupVertexShader() || !SetupGeometryShader())
#endif
            return false;
    }

    const bool drawn = Draw(true, is_indexed);
#ifdef MONO3DS_H36S
    if (drawn) {
        ++H36Timing::times.gpu_batches;
        H36Timing::times.gpu_inputs += regs.pipeline.num_vertices;
    }
#endif
    return drawn;
}

#ifdef MONO3DS_H36S
template <typename Issue>
static inline void DiagnosticDraw(const OpenGLState& state, Issue issue) {
    using namespace H36Timing;
    if (!phase) { issue(); return; }
    if (paths.errors) return;
    const int stage = Stage();
    if (stage >= 4) {
        bool same = paths.last_fb == state.draw.draw_framebuffer;
        paths.targets += !same;
        paths.last_fb = state.draw.draw_framebuffer;
        const auto pipe = state.draw.program_pipeline;
        paths.pipelines += paths.last_pipeline != pipe;
        same &= pipe && paths.last_pipeline == pipe;
        paths.last_pipeline = pipe;
        for (unsigned i = 0; i < 3; ++i) {
            const auto& unit = state.texture_units[i];
            const bool changed = paths.last_tex[i] != unit.texture_2d ||
                                 paths.last_sampler[i] != unit.sampler;
            paths.tex_changes += changed;
            ++paths.tex_requests;
            same &= !changed;
            paths.last_tex[i] = unit.texture_2d;
            paths.last_sampler[i] = unit.sampler;
        }
        paths.adjacent += same;
    }
    if (stage <= 4) { ++paths.withheld; return; }
    if (stage == 5) glEnable(GL_RASTERIZER_DISCARD);
    issue();
    ++paths.issued;
    if (stage == 5) {
        glDisable(GL_RASTERIZER_DISCARD);
        ++paths.discard;
    }
    if (stage >= 8) ++paths.full;
}
#define H36_DRAW39(call) DiagnosticDraw(state, [&]{ call; })
#else
#define H36_DRAW39(call) call
#endif
bool RasterizerOpenGL::AccelerateDrawBatchInternal(bool is_indexed) {
    const GLenum primitive_mode = MakePrimitiveMode(regs.pipeline.triangle_topology);
    const auto vertex_array_info = AnalyzeVertexArray(is_indexed);

    if (vertex_array_info.Invalid()) {
        // Do not draw anything if the vertex array is invalid.
        return true;
    }

    if (vertex_array_info.vs_input_size > VERTEX_BUFFER_SIZE) {
        LOG_WARNING(Render_OpenGL, "Too large vertex input size {}",
                    vertex_array_info.vs_input_size);
        return false;
    }

    state.draw.vertex_buffer = vertex_buffer.GetHandle();
    state.Apply();

    u8* buffer_ptr;
    GLintptr buffer_offset;
    bool vertex_wrapped;
    std::tie(buffer_ptr, buffer_offset, vertex_wrapped) =
        vertex_buffer.Map(vertex_array_info.vs_input_size, 4);
#ifdef MONO3DS_H36S
    if (vertex_wrapped)
        geometry_history.Clear();
    geometry_history.written = false;
#endif
    SetupVertexArray(buffer_ptr, buffer_offset, vertex_array_info.vs_input_index_min,
                     vertex_array_info.vs_input_index_max);
#ifdef MONO3DS_H36S
    // Reused offsets precede this reservation. Do not spend ring capacity
    // when every active loader reused an existing range.
    if (!geometry_history.written) ++H36Timing::times.empty_reservations;
    vertex_buffer.Unmap(geometry_history.written ? vertex_array_info.vs_input_size : 0);
#else
    vertex_buffer.Unmap(vertex_array_info.vs_input_size);
#endif

#ifdef MONO3DS_H36S
    if (H36Timing::phase) {
        ++H36Timing::paths.vertex;
        H36Timing::paths.index += is_indexed;
    }
    if (H36Timing::Stage() != 3)
#endif
    {
        H36_TIME(shader);
        curr_shader_manager->ApplyTo(state, accurate_mul);
    }
    state.Apply();

    if (is_indexed) {
        bool index_u16 = regs.pipeline.index_array.format != 0;
        std::size_t index_buffer_size = regs.pipeline.num_vertices * (index_u16 ? 2 : 1);

        if (index_buffer_size > INDEX_BUFFER_SIZE) {
            LOG_WARNING(Render_OpenGL, "Too large index input size {}", index_buffer_size);
            return false;
        }

        const u8* index_data =
            memory.GetPhysicalPointer(regs.pipeline.vertex_attributes.GetPhysicalBaseAddress() +
                                      regs.pipeline.index_array.offset);
#ifdef MONO3DS_H36S
        auto& cache = recent_indices;
        if (cache.owner != &index_buffer)
            cache.Reset(&index_buffer);
        const bool small = index_buffer_size && index_buffer_size <= cache.entries.front().bytes.size();
        const auto hit = small ? std::find_if(cache.entries.begin(), cache.entries.end(),
            [&](const auto& item) {
                return item.size == index_buffer_size &&
                       std::memcmp(item.bytes.data(), index_data, index_buffer_size) == 0;
            }) : cache.entries.end();
        if (!small) ++H36Timing::times.mesh_index_checks;
        if (!small && cache.meshes.Lookup(index_data,index_buffer_size,buffer_offset)) {
            ++H36Timing::times.mesh_index_hits;
            ++H36Timing::times.index_reuse;
            H36Timing::times.mesh_index_bytes += index_buffer_size;
        } else if (hit != cache.entries.end()) {
            buffer_offset = hit->offset;
            ++H36Timing::times.index_reuse;
        } else {
            bool wrapped;
            std::tie(buffer_ptr, buffer_offset, wrapped) = index_buffer.Map(index_buffer_size, 4);
            if (wrapped)
                cache.Reset(&index_buffer);
            if (small) {
                auto& item = cache.entries[cache.next++ % cache.entries.size()];
                item.size = index_buffer_size;
                item.offset = buffer_offset;
                std::memcpy(item.bytes.data(), index_data, index_buffer_size);
                index_data = item.bytes.data();
            } else {
                index_data = cache.meshes.Save(index_data,index_buffer_size,buffer_offset);
            }
            std::memcpy(buffer_ptr, index_data, index_buffer_size);
            index_buffer.Unmap(index_buffer_size);
        }
#else
        std::tie(buffer_ptr, buffer_offset, std::ignore) = index_buffer.Map(index_buffer_size, 4);
        std::memcpy(buffer_ptr, index_data, index_buffer_size);
        index_buffer.Unmap(index_buffer_size);
#endif

#ifdef MONO3DS_H36S
        if (vertex_array_info.vs_input_index_min == 0) {
            H36_SUBMIT(index_zero);
            H36_DRAW39(glDrawElements(primitive_mode, regs.pipeline.num_vertices,
                           index_u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE,
                           reinterpret_cast<const void*>(buffer_offset)));
            return true;
        }
        H36_SUBMIT(index_base);
#endif
        H36_DRAW39(glDrawRangeElementsBaseVertex(primitive_mode, vertex_array_info.vs_input_index_min,
                                      vertex_array_info.vs_input_index_max,
                                      regs.pipeline.num_vertices,
                                      index_u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE,
                                      reinterpret_cast<const void*>(buffer_offset),
                                      -static_cast<GLint>(vertex_array_info.vs_input_index_min)));
    } else {
        H36_SUBMIT(draw);
        H36_DRAW39(glDrawArrays(primitive_mode, 0, regs.pipeline.num_vertices));
    }
    return true;
}

void RasterizerOpenGL::DrawTriangles() {
    if (vertex_batch.empty())
        return;
    Draw(false, false);
}

bool RasterizerOpenGL::Draw(bool accelerate, bool is_indexed) {
    H36_TIME(batch);
#ifdef MONO3DS_H36S
    const auto stage = H36Timing::Stage();
    auto& path = H36Timing::paths;
    if (stage == 0) {
        ++path.zero;
        if (!accelerate) vertex_batch.clear();
        return true;
    }
#endif
    MICROPROFILE_SCOPE(OpenGL_Drawing);
    const DebugScope scope(runtime, Common::Vec4f{}, "RasterizerOpenGL::Draw");

    SyncDrawState();

    const bool shadow_rendering = regs.framebuffer.IsShadowRendering();
    const bool has_stencil = regs.framebuffer.HasStencil();

    const bool write_color_fb = shadow_rendering || state.color_mask.red_enabled == GL_TRUE ||
                                state.color_mask.green_enabled == GL_TRUE ||
                                state.color_mask.blue_enabled == GL_TRUE ||
                                state.color_mask.alpha_enabled == GL_TRUE;

    const bool write_depth_fb =
        (state.depth.test_enabled && state.depth.write_mask == GL_TRUE) ||
        (has_stencil && state.stencil.test_enabled && state.stencil.write_mask != 0);

    const bool using_color_fb =
        regs.framebuffer.framebuffer.GetColorBufferPhysicalAddress() != 0 && write_color_fb;
    const bool using_depth_fb =
        !shadow_rendering && regs.framebuffer.framebuffer.GetDepthBufferPhysicalAddress() != 0 &&
        (write_depth_fb || regs.framebuffer.output_merger.depth_test_enable != 0 ||
         (has_stencil && state.stencil.test_enabled));

    const auto fb_helper = res_cache.GetFramebufferSurfaces(using_color_fb, using_depth_fb);
    const Framebuffer* framebuffer = fb_helper.Framebuffer();
    if (!framebuffer->color_id && framebuffer->shadow_rendering) {
        return true;
    }

    const auto draw_rect = fb_helper.DrawRect();
    if (draw_rect.GetArea() == 0) {
        return true;
    }

    // Bind the framebuffer surfaces
    if (shadow_rendering) {
        state.image_shadow_buffer = framebuffer->Attachment(SurfaceType::Color);
    } else {
        state.image_shadow_buffer = res_cache.GetSurface(VideoCore::NULL_SURFACE_ID).Handle();
    }
    state.draw.draw_framebuffer = framebuffer->Handle();

    // Sync the viewport
    const auto viewport = fb_helper.Viewport();
    state.viewport.x = static_cast<GLint>(viewport.x);
    state.viewport.y = static_cast<GLint>(viewport.y);
    state.viewport.width = static_cast<GLsizei>(viewport.width);
    state.viewport.height = static_cast<GLsizei>(viewport.height);

    // Viewport can have negative offsets or larger dimensions than our framebuffer sub-rect.
    // Enable scissor test to prevent drawing outside of the framebuffer region
    state.scissor.enabled = true;
    state.scissor.x = draw_rect.left;
    state.scissor.y = draw_rect.bottom;
    state.scissor.width = draw_rect.GetWidth();
    state.scissor.height = draw_rect.GetHeight();

    // Update scissor uniforms
    const auto [scissor_x1, scissor_y2, scissor_x2, scissor_y1] = fb_helper.Scissor();
    if (fs_data.scissor_x1 != scissor_x1 || fs_data.scissor_x2 != scissor_x2 ||
        fs_data.scissor_y1 != scissor_y1 || fs_data.scissor_y2 != scissor_y2) {

        fs_data.scissor_x1 = scissor_x1;
        fs_data.scissor_x2 = scissor_x2;
        fs_data.scissor_y1 = scissor_y1;
        fs_data.scissor_y2 = scissor_y2;
        fs_data_dirty = true;
    }

#ifdef MONO3DS_H36S
    if (H36Timing::phase) ++path.fb;
    if (stage == 1) {
        state.Apply();
        if (!accelerate) vertex_batch.clear();
        return true;
    }
#endif
    // Sync and bind the texture surfaces
    {
        H36_TIME(texture);
        SyncTextureUnits(framebuffer);
    }
    state.Apply();

#ifdef MONO3DS_H36S
    if (H36Timing::phase) ++path.tex;
    if (stage == 2 || stage == 3) {
        if (!accelerate) vertex_batch.clear();
        return stage == 2 || !accelerate || AccelerateDrawBatchInternal(is_indexed);
    }
    if (H36Timing::phase) ++path.prepared;
#endif
    // Sync and bind the shader
    {
        H36_TIME(shader);
        curr_shader_manager->UseFragmentShader(regs, user_config);
    }

    // Sync the LUTs within the texture buffer
    SyncAndUploadLUTs();
    SyncAndUploadLUTsLF();

    // Sync the uniform data
    UploadUniforms(accelerate);

    // Draw the vertex batch
    bool succeeded = true;
    if (accelerate) {
        succeeded = AccelerateDrawBatchInternal(is_indexed);
    } else {
        state.draw.vertex_array = sw_vao.handle;
        state.draw.vertex_buffer = vertex_buffer.GetHandle();
        curr_shader_manager->UseTrivialVertexShader();
        curr_shader_manager->UseTrivialGeometryShader();
        {
            H36_TIME(shader);
            curr_shader_manager->ApplyTo(state, accurate_mul);
        }
        state.Apply();

        std::size_t max_vertices = 3 * (VERTEX_BUFFER_SIZE / (3 * sizeof(HardwareVertex)));
        for (std::size_t base_vertex = 0; base_vertex < vertex_batch.size();
             base_vertex += max_vertices) {
            const std::size_t vertices = std::min(max_vertices, vertex_batch.size() - base_vertex);
            const std::size_t vertex_size = vertices * sizeof(HardwareVertex);

            const auto [vbo, offset, _] = vertex_buffer.Map(vertex_size, sizeof(HardwareVertex));
#ifdef MONO3DS_H36S
            if (_)
                geometry_history.Clear();
#endif
            std::memcpy(vbo, vertex_batch.data() + base_vertex, vertex_size);
            vertex_buffer.Unmap(vertex_size);

            H36_SUBMIT(draw);
            H36_DRAW39(glDrawArrays(GL_TRIANGLES, static_cast<GLint>(offset / sizeof(HardwareVertex)),
                         static_cast<GLsizei>(vertices)));
        }
    }

    // Resolve after drawing, slow initial approach to ensure the MSAA and non-MSAA buffers are
    // always in sync
    if (framebuffer->color_id != VideoCore::SurfaceId{}) {
        Surface& color_surface = res_cache.GetSurface(framebuffer->color_id);
        if (color_surface.GetSampleCount() > 1) {
            runtime.ResolveTexture(color_surface, framebuffer->color_level);
        }
    }

    if (framebuffer->depth_id != VideoCore::SurfaceId{}) {
        Surface& depth_surface = res_cache.GetSurface(framebuffer->depth_id);
        if (depth_surface.GetSampleCount() > 1) {
            runtime.ResolveTexture(depth_surface, framebuffer->depth_level);
        }
    }

    vertex_batch.clear();

    if (shadow_rendering) {
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                        GL_TEXTURE_UPDATE_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT);
    }

    return succeeded;
}

#undef H36_DRAW39
void RasterizerOpenGL::SyncTextureUnits(const Framebuffer* framebuffer) {
    using TextureType = Pica::TexturingRegs::TextureConfig::TextureType;

    // Reset transient draw state
    state.color_buffer.texture_2d = 0;
    user_config = {};

    const auto pica_textures = regs.texturing.GetTextures();
    for (u32 texture_index = 0; texture_index < pica_textures.size(); ++texture_index) {
        const auto& texture = pica_textures[texture_index];

        // If the texture unit is disabled unbind the corresponding gl unit
        if (!texture.enabled) {
            switch (texture.config.type.Value()) {
            case TextureType::TextureCube:
            case TextureType::ShadowCube: {
                state.texture_units[texture_index].texture_2d =
                    res_cache.GetSurface(VideoCore::NULL_SURFACE_CUBE_ID).Handle();
                state.texture_units[texture_index].target = GL_TEXTURE_CUBE_MAP;
                break;
            }
            default: {
                state.texture_units[texture_index].texture_2d =
                    res_cache.GetSurface(VideoCore::NULL_SURFACE_ID).Handle();
                state.texture_units[texture_index].target = GL_TEXTURE_2D;
                break;
            }
            }
            continue;
        }

        // Handle special tex0 configurations
        if (texture_index == 0) {
            switch (texture.config.type.Value()) {
            case TextureType::Shadow2D: {
                Surface& surface = res_cache.GetTextureSurface(texture);
                surface.flags |= VideoCore::SurfaceFlagBits::ShadowSource;
                state.image_shadow_texture_px = surface.Handle();
                continue;
            }
            case TextureType::ShadowCube: {
                BindShadowCube(texture);
                continue;
            }
            case TextureType::TextureCube: {
                BindTextureCube(texture);
                continue;
            }
            default:
                UnbindSpecial();
            }
        }

        // Sync texture unit sampler
        Sampler& sampler = res_cache.GetSampler(texture.config);
        state.texture_units[texture_index].sampler = sampler.Handle();

        // Bind the texture provided by the rasterizer cache
        Surface& surface = res_cache.GetTextureSurface(texture);
        if (!IsFeedbackLoop(texture_index, framebuffer, surface)) {
            BindMaterial(texture_index, surface);
            state.texture_units[texture_index].texture_2d = surface.Handle();
            state.texture_units[texture_index].target = GL_TEXTURE_2D;
        }
    }

    if (emulate_minmax_blend && !driver.HasShaderFramebufferFetch()) {
        state.color_buffer.texture_2d = framebuffer->Attachment(SurfaceType::Color);
    }
}

void RasterizerOpenGL::BindShadowCube(const Pica::TexturingRegs::FullTextureConfig& texture) {
    using CubeFace = Pica::TexturingRegs::CubeFace;
    auto info = Pica::Texture::TextureInfo::FromPicaRegister(texture.config, texture.format);
    constexpr std::array faces = {
        CubeFace::PositiveX, CubeFace::NegativeX, CubeFace::PositiveY,
        CubeFace::NegativeY, CubeFace::PositiveZ, CubeFace::NegativeZ,
    };

    for (CubeFace face : faces) {
        const u32 binding = static_cast<u32>(face);
        info.physical_address = regs.texturing.GetCubePhysicalAddress(face);

        VideoCore::SurfaceId surface_id = res_cache.GetTextureSurface(info);
        Surface& surface = res_cache.GetSurface(surface_id);
        surface.flags |= VideoCore::SurfaceFlagBits::ShadowSource;
        state.image_shadow_texture[binding] = surface.Handle();
    }
}

void RasterizerOpenGL::BindTextureCube(const Pica::TexturingRegs::FullTextureConfig& texture) {
    using CubeFace = Pica::TexturingRegs::CubeFace;
    const VideoCore::TextureCubeConfig config = {
        .px = regs.texturing.GetCubePhysicalAddress(CubeFace::PositiveX),
        .nx = regs.texturing.GetCubePhysicalAddress(CubeFace::NegativeX),
        .py = regs.texturing.GetCubePhysicalAddress(CubeFace::PositiveY),
        .ny = regs.texturing.GetCubePhysicalAddress(CubeFace::NegativeY),
        .pz = regs.texturing.GetCubePhysicalAddress(CubeFace::PositiveZ),
        .nz = regs.texturing.GetCubePhysicalAddress(CubeFace::NegativeZ),
        .width = texture.config.width,
        .levels = texture.config.lod.max_level + 1,
        .format = texture.format,
    };

    Surface& surface = res_cache.GetTextureCube(config);
    Sampler& sampler = res_cache.GetSampler(texture.config);
    state.texture_units[0].target = GL_TEXTURE_CUBE_MAP;
    state.texture_units[0].texture_2d = surface.Handle();
    state.texture_units[0].sampler = sampler.Handle();
}

void RasterizerOpenGL::BindMaterial(u32 texture_index, Surface& surface) {
    if (!surface.IsCustom()) {
        return;
    }

    const GLuint sampler = state.texture_units[texture_index].sampler;
    if (surface.HasNormalMap()) {
        if (regs.lighting.disable) {
            LOG_WARNING(Render_OpenGL, "Custom normal map used but scene has no light enabled");
        }
        glActiveTexture(TextureUnits::TextureNormalMap.Enum());
        glBindTexture(GL_TEXTURE_2D, surface.Handle(2));
        glBindSampler(TextureUnits::TextureNormalMap.id, sampler);
        user_config.use_custom_normal.Assign(1);
    }
}

bool RasterizerOpenGL::IsFeedbackLoop(u32 texture_index, const Framebuffer* framebuffer,
                                      Surface& surface) {
    const GLuint color_attachment = framebuffer->Attachment(SurfaceType::Color);
    const bool is_feedback_loop = color_attachment == surface.Handle();
    if (!is_feedback_loop) {
        return false;
    }

    state.texture_units[texture_index].texture_2d = surface.CopyHandle();
    return true;
}

void RasterizerOpenGL::UnbindSpecial() {
    state.texture_units[0].texture_2d = 0;
    state.texture_units[0].target = GL_TEXTURE_2D;
    state.image_shadow_texture_px = 0;
    state.image_shadow_texture_nx = 0;
    state.image_shadow_texture_py = 0;
    state.image_shadow_texture_ny = 0;
    state.image_shadow_texture_pz = 0;
    state.image_shadow_texture_nz = 0;
    state.image_shadow_buffer = 0;
}

void RasterizerOpenGL::FlushAll() {
    res_cache.FlushAll();
}

void RasterizerOpenGL::FlushRegion(PAddr addr, u32 size) {
    res_cache.FlushRegion(addr, size);
}

void RasterizerOpenGL::InvalidateRegion(PAddr addr, u32 size) {
    res_cache.InvalidateRegion(addr, size);
}

void RasterizerOpenGL::FlushAndInvalidateRegion(PAddr addr, u32 size) {
    res_cache.FlushRegion(addr, size);
    res_cache.InvalidateRegion(addr, size);
}

void RasterizerOpenGL::ClearAll(bool flush) {
    res_cache.ClearAll(flush);
}

bool RasterizerOpenGL::AccelerateDisplayTransfer(const Pica::DisplayTransferConfig& config) {
    H36_TIME(display_transfer);
#ifdef MONO3DS_H36S
    if (H36Timing::phase) ++H36Timing::paths.transfers;
#endif
    return res_cache.AccelerateDisplayTransfer(config);
}

bool RasterizerOpenGL::AccelerateTextureCopy(const Pica::DisplayTransferConfig& config) {
    H36_TIME(texture_copy);
    return res_cache.AccelerateTextureCopy(config);
}

bool RasterizerOpenGL::AccelerateFill(const Pica::MemoryFillConfig& config) {
    H36_TIME(fill_transfer);
    return res_cache.AccelerateFill(config);
}

bool RasterizerOpenGL::AccelerateDisplay(const Pica::FramebufferConfig& config,
                                         PAddr framebuffer_addr, u32 pixel_stride,
                                         ScreenInfo& screen_info) {
    if (framebuffer_addr == 0) {
        return false;
    }
    MICROPROFILE_SCOPE(OpenGL_Display);

    VideoCore::SurfaceParams src_params;
    src_params.addr = framebuffer_addr;
    src_params.width = std::min(config.width.Value(), pixel_stride);
    src_params.height = config.height;
    src_params.stride = pixel_stride;
    src_params.is_tiled = false;
    src_params.pixel_format = VideoCore::PixelFormatFromGPUPixelFormat(config.color_format);
    src_params.UpdateParams();

    const auto [src_surface_id, src_rect] =
        res_cache.GetSurfaceSubRect(src_params, VideoCore::ScaleMatch::Ignore, true);
    if (!src_surface_id) {
        return false;
    }

    const DebugScope scope{runtime,
                           Common::Vec4f{0.f, 1.f, 1.f, 1.f},
                           "RasterizerOpenGL::AccelerateDisplay ({}x{} {} at {:#X})",
                           src_params.width,
                           src_params.height,
                           VideoCore::PixelFormatAsString(src_params.pixel_format),
                           src_params.addr};

    const Surface& src_surface = res_cache.GetSurface(src_surface_id);
    const u32 scaled_width = src_surface.GetScaledWidth();
    const u32 scaled_height = src_surface.GetScaledHeight();

    screen_info.display_texcoords = Common::Rectangle<float>(
        (float)src_rect.bottom / (float)scaled_height, (float)src_rect.left / (float)scaled_width,
        (float)src_rect.top / (float)scaled_height, (float)src_rect.right / (float)scaled_width);

    screen_info.display_texture = src_surface.Handle();

    return true;
}

void RasterizerOpenGL::SyncAndUploadLUTsLF() {
    constexpr std::size_t max_size =
        sizeof(Common::Vec2f) * 256 * Pica::LightingRegs::NumLightingSampler +
        sizeof(Common::Vec2f) * 128; // fog

    if (!pica.lighting.lut_dirty && !pica.fog.lut_dirty) {
        return;
    }
#ifdef MONO3DS_H36S
    auto& t = H36Timing::times;
    for (u32 bits = pica.lighting.lut_dirty; bits; bits &= bits - 1) {
        const unsigned i = std::countr_zero(bits);
        if (lighting_history[i].Same(pica.lighting.luts[i], t.lighting_hits))
            pica.lighting.lut_dirty &= ~(1u << i);
    }
    if (pica.fog.lut_dirty && fog_history.Same(pica.fog.lut, t.fog_hits))
        pica.fog.lut_dirty = false;
    if (!pica.lighting.lut_dirty && !pica.fog.lut_dirty)
        return;
#endif

    std::size_t bytes_used = 0;
    glBindBuffer(GL_TEXTURE_BUFFER, texture_lf_buffer.GetHandle());
    const auto [buffer, offset, invalidate] =
        texture_lf_buffer.Map(max_size, sizeof(Common::Vec4f));

    if (invalidate) {
        pica.lighting.lut_dirty = pica.lighting.LutAllDirty;
        pica.fog.lut_dirty = true;
    }

    // Sync the lighting luts
    while (pica.lighting.lut_dirty) {
        const u32 index = std::countr_zero(pica.lighting.lut_dirty);
        pica.lighting.lut_dirty &= ~(1 << index);

        Common::Vec2f* new_data = reinterpret_cast<Common::Vec2f*>(buffer + bytes_used);
        const auto& source_lut = pica.lighting.luts[index];
        for (u32 i = 0; i < source_lut.size(); i++) {
            new_data[i] = {source_lut[i].ToFloat(), source_lut[i].DiffToFloat()};
        }
        fs_data.lighting_lut_offset[index / 4][index % 4] =
            static_cast<int>((offset + bytes_used) / sizeof(Common::Vec2f));
        fs_data_dirty = true;
        bytes_used += source_lut.size() * sizeof(Common::Vec2f);
    }

    // Sync the fog lut
    if (pica.fog.lut_dirty) {
        Common::Vec2f* new_data = reinterpret_cast<Common::Vec2f*>(buffer + bytes_used);
        for (u32 i = 0; i < pica.fog.lut.size(); i++) {
            new_data[i] = {pica.fog.lut[i].ToFloat(), pica.fog.lut[i].DiffToFloat()};
        }
        fs_data.fog_lut_offset = static_cast<int>((offset + bytes_used) / sizeof(Common::Vec2f));
        fs_data_dirty = true;
        bytes_used += pica.fog.lut.size() * sizeof(Common::Vec2f);
        pica.fog.lut_dirty = false;
    }

    texture_lf_buffer.Unmap(bytes_used);
}

void RasterizerOpenGL::SyncAndUploadLUTs() {
    constexpr std::size_t max_size =
        sizeof(Common::Vec2f) * 128 * 3 + // proctex: noise + color + alpha
        sizeof(Common::Vec4f) * 256 +     // proctex
        sizeof(Common::Vec4f) * 256;      // proctex diff

    if (!pica.proctex.table_dirty) {
        return;
    }
#ifdef MONO3DS_H36S
    auto& p = pica.proctex;
    auto& hits = H36Timing::times.proc_hits;
    if (p.noise_lut_dirty && proc_history[0].Same(p.noise_table, hits))
        p.noise_lut_dirty.Assign(0);
    if (p.color_map_dirty && proc_history[1].Same(p.color_map_table, hits))
        p.color_map_dirty.Assign(0);
    if (p.alpha_map_dirty && proc_history[2].Same(p.alpha_map_table, hits))
        p.alpha_map_dirty.Assign(0);
    if (p.color_lut_dirty && proc_history[3].Same(p.color_table, hits))
        p.color_lut_dirty.Assign(0);
    if (p.color_diff_lut_dirty && proc_history[4].Same(p.color_diff_table, hits))
        p.color_diff_lut_dirty.Assign(0);
    if (!p.noise_lut_dirty && !p.color_map_dirty && !p.alpha_map_dirty &&
        !p.color_lut_dirty && !p.color_diff_lut_dirty) {
        p.table_dirty = 0;
        return;
    }
#endif

    std::size_t bytes_used = 0;
    glBindBuffer(GL_TEXTURE_BUFFER, texture_buffer.GetHandle());
    const auto [buffer, offset, invalidate] = texture_buffer.Map(max_size, sizeof(Common::Vec4f));

    if (invalidate) {
        pica.proctex.table_dirty = pica.proctex.TableAllDirty;
    }

    // helper function for SyncProcTexNoiseLUT/ColorMap/AlphaMap
    const auto sync_proc_tex_value_lut = [&](const auto& lut, GLint& lut_offset) {
        Common::Vec2f* new_data = reinterpret_cast<Common::Vec2f*>(buffer + bytes_used);
        for (u32 i = 0; i < lut.size(); i++) {
            new_data[i] = {lut[i].ToFloat(), lut[i].DiffToFloat()};
        }
        lut_offset = static_cast<int>((offset + bytes_used) / sizeof(Common::Vec2f));
        fs_data_dirty = true;
        bytes_used += lut.size() * sizeof(Common::Vec2f);
    };

    // Sync the proctex noise lut
    if (pica.proctex.noise_lut_dirty) {
        sync_proc_tex_value_lut(pica.proctex.noise_table, fs_data.proctex_noise_lut_offset);
    }

    // Sync the proctex color map
    if (pica.proctex.color_map_dirty) {
        sync_proc_tex_value_lut(pica.proctex.color_map_table, fs_data.proctex_color_map_offset);
    }

    // Sync the proctex alpha map
    if (pica.proctex.alpha_map_dirty) {
        sync_proc_tex_value_lut(pica.proctex.alpha_map_table, fs_data.proctex_alpha_map_offset);
    }

    // Sync the proctex lut
    if (pica.proctex.color_lut_dirty) {
        Common::Vec4f* new_data = reinterpret_cast<Common::Vec4f*>(buffer + bytes_used);
        for (u32 i = 0; i < pica.proctex.color_table.size(); i++) {
            new_data[i] = pica.proctex.color_table[i].ToVector() / 255.0f;
        }
        fs_data.proctex_lut_offset =
            static_cast<int>((offset + bytes_used) / sizeof(Common::Vec4f));
        fs_data_dirty = true;
        bytes_used += pica.proctex.color_table.size() * sizeof(Common::Vec4f);
    }

    // Sync the proctex difference lut
    if (pica.proctex.color_diff_lut_dirty) {
        Common::Vec4f* new_data = reinterpret_cast<Common::Vec4f*>(buffer + bytes_used);
        for (u32 i = 0; i < pica.proctex.color_diff_table.size(); i++) {
            new_data[i] = pica.proctex.color_diff_table[i].ToVector() / 255.0f;
        }
        fs_data.proctex_diff_lut_offset =
            static_cast<int>((offset + bytes_used) / sizeof(Common::Vec4f));
        fs_data_dirty = true;
        bytes_used += pica.proctex.color_diff_table.size() * sizeof(Common::Vec4f);
    }

    pica.proctex.table_dirty = 0;

    texture_buffer.Unmap(bytes_used);
}

void RasterizerOpenGL::UploadUniforms(bool accelerate_draw) {
    // glBindBufferRange also changes the generic buffer binding point, so we sync the state
    // first.
    state.draw.uniform_buffer = uniform_buffer.GetHandle();
    state.Apply();

    bool sync_vs_pica = accelerate_draw && pica.vs_setup.uniforms_dirty;
    if (!sync_vs_pica && !vs_data_dirty && !fs_data_dirty) {
        return;
    }

    std::size_t uniform_size =
        uniform_size_aligned_vs_pica + uniform_size_aligned_vs + uniform_size_aligned_fs;
#ifdef MONO3DS_H36S
    ++H36Timing::times.uniform_requests;
    auto& recent = recent_uniforms;
    if (recent.owner != &uniform_buffer)
        recent.Reset(&uniform_buffer);
    const GLuint handle = uniform_buffer.GetHandle();
    if (vs_data_dirty && recent.vs.Bind(handle, UniformBindings::VSData, vs_data))
        vs_data_dirty = false;
    if (fs_data_dirty && recent.fs.Bind(handle, UniformBindings::FSData, fs_data))
        fs_data_dirty = false;
    VSPicaUniformData vs_uniforms{};
    const bool prepared = sync_vs_pica;
    if (prepared) {
        vs_uniforms.SetFromRegs(pica.vs_setup);
        if (recent.pica.Bind(handle, UniformBindings::VSPicaData, vs_uniforms)) {
            sync_vs_pica = false;
            pica.vs_setup.uniforms_dirty = false;
        }
    }
    if (!sync_vs_pica && !vs_data_dirty && !fs_data_dirty) {
        ++H36Timing::times.uniform_skips;
        return;
    }
    // Only map the dirty uniforms. On wrap all three bindings must be rebuilt.
    const std::size_t dirty_size = (vs_data_dirty ? uniform_size_aligned_vs : 0) +
                                   (fs_data_dirty ? uniform_size_aligned_fs : 0) +
                                   (sync_vs_pica ? uniform_size_aligned_vs_pica : 0);
    const auto start = Common::AlignUp<std::size_t>(uniform_buffer.Position(), uniform_buffer_alignment);
    if (start + dirty_size <= static_cast<std::size_t>(uniform_buffer.GetSize()))
        uniform_size = dirty_size;
#endif
    std::size_t used_bytes = 0;

    const auto [uniforms, offset, invalidate] =
        uniform_buffer.Map(uniform_size, uniform_buffer_alignment);
#ifdef MONO3DS_H36S
    // Publish the writes before changing the indexed bindings of a mapped buffer.
    const bool bind_vs = vs_data_dirty || invalidate;
    const bool bind_fs = fs_data_dirty || invalidate;
    const bool bind_pica = sync_vs_pica || invalidate;
#endif
#ifdef MONO3DS_H36S
    if (invalidate)
        recent.Reset(&uniform_buffer);
#endif

    if (vs_data_dirty || invalidate) {
#ifdef MONO3DS_H36S
        recent.vs.Remember(vs_data, offset + used_bytes);
#endif
        std::memcpy(uniforms + used_bytes, &vs_data, sizeof(vs_data));
#ifndef MONO3DS_H36S
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::VSData, uniform_buffer.GetHandle(),
                          offset + used_bytes, sizeof(vs_data));
#endif
        vs_data_dirty = false;
        used_bytes += uniform_size_aligned_vs;
    }

    if (fs_data_dirty || invalidate) {
#ifdef MONO3DS_H36S
        recent.fs.Remember(fs_data, offset + used_bytes);
#endif
        std::memcpy(uniforms + used_bytes, &fs_data, sizeof(fs_data));
#ifndef MONO3DS_H36S
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::FSData, uniform_buffer.GetHandle(),
                          offset + used_bytes, sizeof(fs_data));
#endif
        fs_data_dirty = false;
        used_bytes += uniform_size_aligned_fs;
    }

    if (sync_vs_pica || invalidate) {
#ifdef MONO3DS_H36S
        if (!prepared)
            vs_uniforms.SetFromRegs(pica.vs_setup);
        recent.pica.Remember(vs_uniforms, offset + used_bytes);
#else
        VSPicaUniformData vs_uniforms;
        vs_uniforms.SetFromRegs(pica.vs_setup);
#endif
        std::memcpy(uniforms + used_bytes, &vs_uniforms, sizeof(vs_uniforms));
#ifndef MONO3DS_H36S
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::VSPicaData,
                          uniform_buffer.GetHandle(), offset + used_bytes, sizeof(vs_uniforms));
#endif
        pica.vs_setup.uniforms_dirty = false;
        used_bytes += uniform_size_aligned_vs_pica;
    }

    uniform_buffer.Unmap(used_bytes);
#ifdef MONO3DS_H36S
    GLintptr at = offset;
    if (bind_vs) {
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::VSData, handle, at, sizeof(vs_data));
        at += uniform_size_aligned_vs;
    }
    if (bind_fs) {
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::FSData, handle, at, sizeof(fs_data));
        at += uniform_size_aligned_fs;
    }
    if (bind_pica)
        glBindBufferRange(GL_UNIFORM_BUFFER, UniformBindings::VSPicaData, handle, at, sizeof(vs_uniforms));
#endif
}

} // namespace OpenGL
