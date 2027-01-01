// Mono3DS H36S diagnostic build. GPL-3.0-or-later
#pragma once
#ifdef MONO3DS_H36S
#include <chrono>
#include <time.h>
#include <array>
#include <cstdio>
namespace H36Timing {
inline thread_local char phase{};
inline thread_local bool requested{}, done{};
// Alternate normal, exact texel conversion, and diagnostic drain windows.
inline constexpr char sequence[] = "w9b9b9b9s9s98zG8G89";
inline bool Warm() { return phase == 'w' || phase == 'z'; }
inline int Stage() {
    return phase == 'G' || phase == 'z' || phase == '8' ? 8 : 9;
}
inline thread_local bool use_copy{};
inline bool Hide() { return Stage() < 9; }
inline bool Minimal() { return Stage() == 6 || Stage() == 7; }
inline bool NoGeometry() { return Stage() == 6 || phase == 'G' || phase == 'z'; }
inline bool Synthetic() { return Stage() < 8 || NoGeometry(); }
inline thread_local bool display_pass{};
struct Paths {
    unsigned copied{}, drains{}, sso{}, fallback{};
    double drain_ms{};
    unsigned enums{}, enum_sites{}, blits{}, eligible{}, hints{}, flips{}, conversions{};
    unsigned zero{}, fb{}, tex{}, vertex{}, index{}, prepared{}, withheld{}, discard{},
        issued{}, no_gs{}, minimal{}, full{}, shown{}, hidden{}, transfers{}, errors{},
        targets{}, pipelines{}, adjacent{}, tex_changes{}, tex_requests{}, bindings{};
    unsigned last_fb{}, last_pipeline{}, last_tex[3]{}, last_sampler[3]{};
    bool unsafe{};
    bool Active() const {
        const int s = Stage();
        if (errors || unsafe || !transfers || (s==9 ? (!shown || hidden) : (!hidden || shown))) return false;
        if ((s==0) != bool(zero) || (s>=1)!=bool(fb) || (s>=2)!=bool(tex) ||
            (s>=3)!=bool(vertex) || (s>=4)!=bool(prepared) || (s>=5)!=bool(issued) ||
            (s==5)!=bool(discard) || NoGeometry()!=bool(no_gs) || Minimal()!=bool(minimal) ||
            (s>=8)!=bool(full)) return false;
        return s!=4 || withheld;
    }
};
inline thread_local Paths paths;
// Keep the shared frontend's pending errors separate from each benchmark window.
// Invalid enums taint the sample. Other errors terminate the probe.
template <typename Read>
inline void CheckGL(unsigned site, Read read) {
    if (!phase) return;
    for (unsigned i=0; i<8; ++i) {
        const unsigned code = read();
        if (!code) return;
        const unsigned bit = 1u << site;
        if (!(paths.enum_sites & bit) || code != 0x0500)
            std::fprintf(stderr,"[Mono3DS D41] GL mode=%c site=%u code=%04x\n",phase,site,code);
        if (code != 0x0500) { ++paths.errors; return; }
        if (site != 0) ++paths.enums;
        paths.enum_sites |= bit;
    }
    ++paths.errors;
}
struct Samples { unsigned count{}, calls{}; long long wall_ns{}, cpu_ns{}; };
inline thread_local Samples samples;
using Clock = std::chrono::steady_clock;
struct Counter {
    Clock::duration elapsed{};
    unsigned count{};
    double Ms() const { return std::chrono::duration<double, std::milli>(elapsed).count(); }
};
// The libretro GL context and performance sampler run on the same thread.
inline thread_local struct Timings {
    Counter batch, texture, shader, map, unmap, draw, binary, link, save;
    Counter vertex, index, uniform, lut, vertex_wrap, index_wrap, uniform_wrap, lut_wrap;
    Counter display_transfer, texture_copy, fill_transfer, discard_hint, display_blit;
    unsigned flipped{}, converted{}, readbacks{};
    Counter index_zero, index_base;
    Counter stage_setup, stage_compile;
    Counter cpu_vertices, pica, fence, prepare, compose, frontend, scheduler, execute;
    unsigned created{}, recycled{}, invalidations{}, path_changes{}, avoided{};
    double gpu_ms{};
    unsigned gpu_samples{}, disjoint{};
    unsigned vertex_inputs{}, indexed_inputs{}, converted_hits{};
    unsigned gpu_batches{}, gpu_inputs{};
    unsigned routing_active{}, routing_known{}, routing_windows{};
    Counter assembly_wait;
    Counter decode[2], decode_wait;
    unsigned parallel_inputs{};
    unsigned stream_binds{}, slot_binds{}, format_changes{};
    unsigned attribute_requests{}, attribute_skips{};
    unsigned stage_reuse{}, program_reuse{}, index_reuse{};
    unsigned uniform_hits{}, uniform_skips{}, uniform_requests{}, history_hits{};
    unsigned mesh_alt{}, mesh_evict{}, mesh_oversize{}, mesh_changed{};
    unsigned mesh_hits{}, mesh_index_hits{}, mesh_index_checks{}, mesh_index_bytes{}, empty_reservations{};
    unsigned geometry_checks{}, geometry_hits{}, geometry_bytes{}, geometry_large{};
    unsigned table_checks{}, table_hits{}, table_bytes{}, lighting_hits{}, fog_hits{}, proc_hits{};
} times;
inline thread_local bool direct_gs{}, lit_stage{}, direct_stage{};
inline thread_local unsigned lit_calls{}, direct_calls{};
inline thread_local Counter lit_time{}, plain_time{};
struct DrawCost {
    std::array<unsigned,3> stages{};
    unsigned count{};
    double later{};
};
inline thread_local DrawCost* next_draw{};
// Pair elapsed time with on-core time for a sparse subset of actual submissions.
struct SubmitSample {
    long long cpu{};
    Clock::time_point start;
    static long long CpuNs() {
        timespec stamp{};
        if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &stamp)) return 0;
        return stamp.tv_sec * 1000000000LL + stamp.tv_nsec;
    }
    SubmitSample() {
        if (phase && ++samples.calls % 31 == 0) {
            cpu = CpuNs();
            start = Clock::now();
        }
    }
    ~SubmitSample() {
        if (!cpu) return;
        const auto elapsed = Clock::now() - start;
        const auto end = CpuNs();
        if (end < cpu) return;
        ++samples.count;
        samples.wall_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
        samples.cpu_ns += end - cpu;
    }
};
struct Scope {
    Counter& counter;
    Clock::time_point start = Clock::now();
    bool submission{};
    ~Scope() {
        const auto elapsed = Clock::now() - start;
        counter.elapsed += elapsed;
        if (submission && phase) {
            (lit_stage ? lit_time : plain_time).elapsed += elapsed;
            lit_calls += lit_stage;
            direct_calls += lit_stage && direct_stage;
        }
        if (submission && next_draw) {
            auto& d = *next_draw;
            next_draw = nullptr;
            const double ms = std::chrono::duration<double,std::milli>(elapsed).count();
            if (++d.count > 1) d.later += ms;
            if (d.count == 1 || d.count == 65 || ms > 100)
                std::fprintf(stderr,"[Mono3DS D41] submit vs=%u gs=%u fs=%u n=%u ms=%.3f subsequent_avg=%.3f\n",
                    d.stages[0],d.stages[1],d.stages[2],d.count,ms,d.count>1 ? d.later/(d.count-1) : 0.);
        }
        ++counter.count;
    }
};
} // namespace H36Timing
#define H36_SUBMIT(name) H36Timing::Scope time_##name{H36Timing::times.name,H36Timing::Clock::now(),true}; H36Timing::SubmitSample sample_##name
#define H36_TIME(name) H36Timing::Scope time_##name{H36Timing::times.name}
#else
#define H36_SUBMIT(name) ((void)0)
#define H36_TIME(name) ((void)0)
#endif
