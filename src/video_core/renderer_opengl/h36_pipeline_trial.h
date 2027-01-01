// Mono3DS H36S diagnostic trial. GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include <map>
#include "video_core/renderer_opengl/gl_state.h"

namespace OpenGL {
class H36PipelineTrial {
    using Key = std::array<GLuint,3>;
    struct Pair {
        OGLPipeline pipe;
        H36Timing::DrawCost timing;
    };
    std::map<GLuint,OGLProgram> programs;
    std::map<Key,Pair> pairs;
    Pair* previous{};
    Key last{};
    bool enabled{};
    static double Since(H36Timing::Clock::time_point start) {
        return std::chrono::duration<double,std::milli>(H36Timing::Clock::now()-start).count();
    }
    bool Prepare(const Key& key, Pair& pair) {
        std::array<GLuint,3> ids{};
        constexpr GLenum types[]{GL_VERTEX_SHADER,GL_GEOMETRY_SHADER,GL_FRAGMENT_SHADER};
        constexpr GLbitfield bits[]{GL_VERTEX_SHADER_BIT,GL_GEOMETRY_SHADER_BIT,GL_FRAGMENT_SHADER_BIT};
        for (unsigned i=0;i<3;++i) {
            if (!key[i]) continue;
            auto& stage=programs[key[i]];
            if (!stage.handle) {
                H36_TIME(link);
                stage.Create(true,std::array{key[i]});
                GLint ok{};
                if (stage.handle) glGetProgramiv(stage.handle,GL_LINK_STATUS,&ok);
                std::fprintf(stderr,"[Mono3DS D41] SSO stage=%u ok=%d ms=%.2f\n",key[i],ok,Since(time_link.start));
                if (!ok) return false;
            }
            ids[i]=stage.handle;
        }
        const auto start=H36Timing::Clock::now();
        pair.pipe.Create();
        if (!pair.pipe.handle) return false;
        const GLuint prior=OpenGLState::GetCurState().draw.program_pipeline;
        glBindProgramPipeline(pair.pipe.handle);
        bool attached=true;
        for (unsigned i=0;i<3;++i) {
            if (!ids[i]) continue;
            glUseProgramStages(pair.pipe.handle,bits[i],ids[i]);
            GLint actual{};
            glGetProgramPipelineiv(pair.pipe.handle,types[i],&actual);
            attached &= GLuint(actual)==ids[i];
        }
        glValidateProgramPipeline(pair.pipe.handle);
        GLint ok{};
        glGetProgramPipelineiv(pair.pipe.handle,GL_VALIDATE_STATUS,&ok);
        glBindProgramPipeline(prior);
        std::fprintf(stderr,"[Mono3DS D41] validate vs=%u gs=%u fs=%u attached=%d ok=%d ms=%.2f\n",
                     key[0],key[1],key[2],int(attached),ok,Since(start));
        if (!ok && glGetProgramPipelineInfoLog) {
            char log[384]{};
            glGetProgramPipelineInfoLog(pair.pipe.handle,sizeof(log),nullptr,log);
            std::fprintf(stderr,"[Mono3DS D41] pipeline error %.380s\n",log);
        }
        return attached && ok;
    }
public:
    void Start() {
        const bool request=std::getenv("MONO3DS_SSO_TRIAL")!=nullptr;
        enabled=request && glProgramParameteri && glGenProgramPipelines &&
            glDeleteProgramPipelines && glUseProgramStages && glBindProgramPipeline &&
            glValidateProgramPipeline && glGetProgramPipelineiv;
        std::fprintf(stderr,"[Mono3DS D41] SSO requested=%d available_and_enabled=%d\n",int(request),int(enabled));
    }
    bool Apply(const Key& key,OpenGLState& state) {
        if (!previous || last!=key) {
            auto [it,fresh]=pairs.try_emplace(key);
            previous=&it->second;
            last=key;
            if (fresh) {
                previous->timing.stages=key;
                if (enabled && (!key[0] || !key[2] || !Prepare(key,*previous))) {
                    // Keep a failed diagnostic combination out of the normal pipeline cache.
                    if (H36Timing::Synthetic()) {
                        ++H36Timing::paths.errors;
                        previous = nullptr;
                        pairs.erase(it);
                        std::fprintf(stderr,"[Mono3DS D41] diagnostic SSO rejected, stopping probe\n");
                        return true;
                    }
                    enabled=false;
                    std::fprintf(stderr,"[Mono3DS D41] SSO failure. Combined fallback for session\n");
                }
            }
        }
        if (H36Timing::phase) {
            if (enabled) ++H36Timing::paths.sso;
            else ++H36Timing::paths.fallback;
        }
        H36Timing::next_draw=&previous->timing;
        state.draw.program_pipeline=enabled ? previous->pipe.handle : 0;
        if (!enabled) return false;
        state.draw.shader_program=0;
        return true;
    }
};
} // namespace OpenGL

