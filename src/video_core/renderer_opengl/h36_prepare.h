// Mono3DS H36S shared GLES shader preparation. GPL-3.0-or-later
#pragma once
#include <atomic>
#include <dlfcn.h>
#include <semaphore>
#include <sys/resource.h>
#include <thread>

namespace OpenGL {
class H36Preparation {
    // Resolve the frontend's EGL implementation without a new core dependency.
    using Ptr = void*;
    Ptr lib{}, display{}, parent{};
    template<class F> F Fn(const char* name) { return reinterpret_cast<F>(dlsym(lib, name)); }
    std::thread worker;
    std::counting_semaphore<2> wake{0};
    std::atomic<bool> stopping{}, unavailable{};
public:
    struct Entry {
        u64 vs{}, gs{};
        GLuint fs{}, vertex{}, geometry{};
        OGLShader owned_vs, owned_gs;
        OGLProgram program;
        std::string vsource, gsource;
        bool lighting{}, linked{};
        std::atomic<bool> ready{};
    };
    std::array<Entry, 16> entries{};
    unsigned count{};
    Entry* pending{};
    bool Start() {
        if (worker.joinable()) return !unavailable.load();
        if (unavailable) return false;
        lib = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) lib = dlopen("libEGL.so", RTLD_LAZY | RTLD_LOCAL);
        if (lib) {
            auto current = Fn<Ptr(*)()>("eglGetCurrentContext");
            auto screen = Fn<Ptr(*)()>("eglGetCurrentDisplay");
            if (current && screen && (parent = current()) && (display = screen())) {
                try {
                    worker = std::thread([this] { Run(); });
                    return true;
                } catch (...) {}
            }
        }
        unavailable = true;
        std::fprintf(stderr, "[Mono3DS D41] No EGL worker; synchronous routing\n");
        return false;
    }
    void Submit(Entry& e) {
        pending = &e;
        wake.release();
    }
    ~H36Preparation() {
        if (worker.joinable()) {
            stopping = true;
            // A submission may still be queued.
            wake.release();
            worker.join();
        }
        if (lib) dlclose(lib);
    }
private:
    void Compile(Entry& e) {
        auto start = H36Timing::Clock::now();
        if (glIsShader(e.fs)) {
            if (!e.vertex) {
                e.owned_vs.Create(e.vsource, GL_VERTEX_SHADER);
                e.vertex = e.owned_vs.handle;
            }
            if (e.lighting && !e.geometry) {
                e.owned_gs.Create(e.gsource, GL_GEOMETRY_SHADER);
                e.geometry = e.owned_gs.handle;
            }
            if (e.vertex && (!e.lighting || e.geometry)) {
                const std::array stages{e.vertex, e.geometry, e.fs};
                e.program.Create(false, stages);
                GLint ok{};
                if (e.program.handle) glGetProgramiv(e.program.handle, GL_LINK_STATUS, &ok);
                glFlush();
                e.linked = ok == GL_TRUE;
            }
        }
        std::fprintf(stderr, "[Mono3DS D41] background link ok=%d ms=%.1f\n", int(e.linked),
            std::chrono::duration<double, std::milli>(H36Timing::Clock::now()-start).count());
    }
    void Run() {
        setpriority(PRIO_PROCESS, 0, 5);
        auto query = Fn<unsigned(*)(Ptr,Ptr,int,int*)>("eglQueryContext");
        auto choose = Fn<unsigned(*)(Ptr,const int*,Ptr*,int,int*)>("eglChooseConfig");
        auto create = Fn<Ptr(*)(Ptr,Ptr,Ptr,const int*)>("eglCreateContext");
        auto surface = Fn<Ptr(*)(Ptr,Ptr,const int*)>("eglCreatePbufferSurface");
        auto bind = Fn<unsigned(*)(Ptr,Ptr,Ptr,Ptr)>("eglMakeCurrent");
        auto destroy = Fn<unsigned(*)(Ptr,Ptr)>("eglDestroyContext");
        auto release = Fn<unsigned(*)(Ptr,Ptr)>("eglDestroySurface");
        constexpr int end=0x3038, config_id=0x3028, client_version=0x3098;
        int id{}, n{};
        Ptr config{}, ctx{}, pb{};
        if (query && choose && create && bind && destroy && query(display,parent,config_id,&id)) {
            const int cfg[]{config_id,id,end}, attrs[]{client_version,3,end};
            if (choose(display,cfg,&config,1,&n) && n)
                ctx = create(display,config,parent,attrs);
        }
        bool active = ctx && bind(display,nullptr,nullptr,ctx);
        if (ctx && !active && surface && release) {
            const int size[]{0x3057,1,0x3056,1,end};
            pb = surface(display,config,size);
            active = pb && bind(display,pb,pb,ctx);
        }
        std::fprintf(stderr, "[Mono3DS D41] EGL shared compiler active=%d\n",int(active));
        if (!active) unavailable = true;
        while (active) {
            wake.acquire();
            if (stopping) break;
            Entry* task = pending;
            Compile(*task);
            task->ready.store(true);
            if (stopping) break;
        }
        if (active) bind(display,nullptr,nullptr,nullptr);
        if (pb) release(display,pb);
        if (ctx) destroy(display,ctx);
    }
};
} // namespace OpenGL

