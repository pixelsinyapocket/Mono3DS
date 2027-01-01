// Copyright 2014-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <array>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <string>
#include <vector>
#include <glad/glad.h>
#include "common/assert.h"
#include "common/logging/log.h"
#include "video_core/renderer_opengl/gl_shader_util.h"
#include "video_core/renderer_opengl/gl_vars.h"

namespace OpenGL {

GLuint LoadShader(std::string_view source, GLenum type, const std::string& debug_name) {
    std::string preamble;
    if (GLES) {
        preamble = R"(#version 320 es

#if defined(GL_ANDROID_extension_pack_es31a)
#extension GL_ANDROID_extension_pack_es31a : enable
#endif // defined(GL_ANDROID_extension_pack_es31a)

#if defined(GL_EXT_clip_cull_distance)
#extension GL_EXT_clip_cull_distance : enable
#endif // defined(GL_EXT_clip_cull_distance)
)";
    } else {
        preamble = "#version 430 core\n";
    }

    std::string_view debug_type;
    switch (type) {
    case GL_VERTEX_SHADER:
        debug_type = "vertex";
        break;
    case GL_GEOMETRY_SHADER:
        debug_type = "geometry";
        break;
    case GL_FRAGMENT_SHADER:
        debug_type = "fragment";
        break;
    default:
        UNREACHABLE();
    }

    std::array<const GLchar*, 2> src_arr{preamble.data(), source.data()};
    std::array<GLint, 2> lengths{static_cast<GLint>(preamble.size()),
                                 static_cast<GLint>(source.size())};
    GLuint shader_id = glCreateShader(type);
    if (shader_id == 0) {
        GLenum err = glGetError();
        LOG_ERROR(Render_OpenGL, "glCreateShader failed for {} shader {} (err {})", debug_type,
                  debug_name, err);
        return shader_id;
    }

    glShaderSource(shader_id, static_cast<GLsizei>(src_arr.size()), src_arr.data(), lengths.data());
    LOG_DEBUG(Render_OpenGL, "Compiling {} shader {}...", debug_type, debug_name);
    glCompileShader(shader_id);

    GLint result = GL_FALSE;
    GLint info_log_length;
    glGetShaderiv(shader_id, GL_COMPILE_STATUS, &result);
    glGetShaderiv(shader_id, GL_INFO_LOG_LENGTH, &info_log_length);

    if (info_log_length > 1) {
        std::vector<char> shader_error(info_log_length);
        glGetShaderInfoLog(shader_id, info_log_length, nullptr, &shader_error[0]);
        if (result == GL_TRUE) {
            LOG_DEBUG(Render_OpenGL, "Compile message for {} shader {}:\n{}", debug_type,
                      debug_name, &shader_error[0]);
        } else {
            LOG_ERROR(Render_OpenGL, "Error compiling {} shader {}:\n{}", debug_type, debug_name,
                      &shader_error[0]);
            LOG_ERROR(Render_OpenGL, "Shader source code:\n{}{}", src_arr[0], src_arr[1]);
        }
    } else if (result == GL_FALSE) {
        LOG_ERROR(Render_OpenGL, "Error compiling {} shader {}:\nNo log produced.", debug_type,
                  debug_name);
    }
#ifdef MONO3DS_H36S
    if (type == GL_VERTEX_SHADER && source.size() >= 35000 && result == GL_TRUE) {
        auto occurrences = [source](std::string_view token) {
            unsigned count=0;
            for (size_t i=0; (i=source.find(token,i))!=std::string_view::npos; i+=token.size()) ++count;
            return count;
        };
        const auto mul=occurrences("sanitize_mul(");
        const auto indexed=occurrences("get_offset_register(");
        std::fprintf(stderr,"[Mono3DS D41] VS detail handle=%u sanitized_calls=%u indexed_reads=%u branches=%u dispatch=%u loops=%u\n",
            shader_id,mul ? mul-1:0,indexed ? indexed-1:0,occurrences("if ("),occurrences("switch (jmp_to"),occurrences("for ("));
        static unsigned captured{};
        if (captured<5 && std::getenv("MONO3DS_CAPTURE_VS")) {
            const auto start=std::chrono::steady_clock::now();
            char path[96];
            std::snprintf(path,sizeof(path),"d41-shaders/stage-%u-%u.vert",++captured,shader_id);
            if (auto* file=std::fopen(path,"wbx")) {
                const bool written=std::fwrite(preamble.data(),1,preamble.size(),file)==preamble.size() &&
                                   std::fwrite(source.data(),1,source.size(),file)==source.size();
                const int closed=std::fclose(file);
                std::fprintf(stderr,"[Mono3DS D41] VS capture %s ok=%d write_ms=%.2f\n",path,int(written&&!closed),
                    std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            }
        }
    }
#endif
    return shader_id;
}

GLuint LoadProgram(bool separable_program, std::span<const GLuint> shaders,
                   const std::string& debug_name) {
    // Link the program
    LOG_DEBUG(Render_OpenGL, "Linking program...");

    GLuint program_id = glCreateProgram();

    for (GLuint shader : shaders) {
        if (shader != 0) {
            glAttachShader(program_id, shader);
        }
    }

    if (separable_program) {
        glProgramParameteri(program_id, GL_PROGRAM_SEPARABLE, GL_TRUE);
    }

#ifndef MONO3DS_H36S
    glProgramParameteri(program_id, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
#endif
    glLinkProgram(program_id);

    // Check the program
    GLint result = GL_FALSE;
    GLint info_log_length;
    glGetProgramiv(program_id, GL_LINK_STATUS, &result);
    glGetProgramiv(program_id, GL_INFO_LOG_LENGTH, &info_log_length);

    if (info_log_length > 1) {
        std::vector<char> program_error(info_log_length);
        glGetProgramInfoLog(program_id, info_log_length, nullptr, &program_error[0]);
        if (result == GL_TRUE) {
            LOG_DEBUG(Render_OpenGL, "Link message for shader {}:\n{}", debug_name,
                      &program_error[0]);
        } else {
            LOG_ERROR(Render_OpenGL, "Error linking shader {}:\n{}", debug_name, &program_error[0]);
        }
    } else if (result == GL_FALSE) {
        LOG_ERROR(Render_OpenGL, "Error linking shader {}: No log produced.", debug_name);
    }

    for (GLuint shader : shaders) {
        if (shader != 0) {
            glDetachShader(program_id, shader);
        }
    }

    return program_id;
}

} // namespace OpenGL
