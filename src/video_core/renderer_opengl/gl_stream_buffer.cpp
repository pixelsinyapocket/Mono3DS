// Copyright 2022 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "common/alignment.h"
#include "common/assert.h"
#include "common/microprofile.h"
#include "video_core/renderer_opengl/gl_driver.h"
#include "video_core/renderer_opengl/gl_stream_buffer.h"
#include "h36s_timing.h"
#ifdef MONO3DS_H36S
#include <cstdio>
#include <cstdlib>
#endif

MICROPROFILE_DEFINE(OpenGL_StreamBuffer, "OpenGL", "Stream Buffer Orphaning",
                    MP_RGB(128, 128, 192));

namespace OpenGL {

#ifdef MONO3DS_H36S
// The H36S vertex, index and uniform paths reserve exactly the used range
// (including alignment). LUT uploads can use only part of a mapping.
static bool PublishOnUnmap(GLenum target, bool persistent, GLsizeiptr size) {
    return !persistent && size > 0 &&
           (target == GL_ARRAY_BUFFER || target == GL_ELEMENT_ARRAY_BUFFER ||
            target == GL_UNIFORM_BUFFER);
}
#endif

OGLStreamBuffer::OGLStreamBuffer(Driver& driver, GLenum target, GLsizeiptr size,
                                 bool prefer_coherent)
    : gl_target(target), buffer_size(size) {
    gl_buffer.Create();
    glBindBuffer(gl_target, gl_buffer.handle);

    GLsizeiptr allocate_size = size;
#ifdef MONO3DS_H36S
    const bool expanded = target == GL_UNIFORM_BUFFER && std::getenv("MONO3DS_D13_CACHE");
    const char* stream = target == GL_ARRAY_BUFFER ? "Vertex" :
                         target == GL_ELEMENT_ARRAY_BUFFER ? "Index" :
                         target == GL_TEXTURE_BUFFER ? "LUT" :
                         target == GL_UNIFORM_BUFFER ? "Uniform" : nullptr;
    if (stream && driver.IsOpenGLES()) {
        // Use an append-only coherent mapping. Map() synchronously remaps the
        // buffer on wrap, invalidating all previously cached uniform offsets.
        if (driver.HasExtBufferStorage() && glBufferStorageEXT) {
            constexpr GLbitfield access = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                                          GL_MAP_COHERENT_BIT_EXT;
            // Keep the draw limits and driver-specific texture view sizes intact.
            const GLsizeiptr capacity =
                target == GL_UNIFORM_BUFFER ? (expanded ? 8 : 4) * 1024 * 1024 : size;
            glBufferStorageEXT(target, capacity, nullptr, access);
            mapped_ptr = static_cast<u8*>(glMapBufferRange(target, 0, capacity, access));
            if (mapped_ptr) {
                buffer_size = capacity;
                persistent = coherent = true;
                std::fprintf(stderr, "[Mono3DS D41] %s stream: coherent EXT %d KiB\n",
                             stream, int(capacity / 1024));
                return;
            }
            // Immutable storage cannot be repurposed with glBufferData.
            gl_buffer.Release();
            gl_buffer.Create();
            glBindBuffer(target, gl_buffer.handle);
        }
        std::fprintf(stderr, "[Mono3DS D41] %s stream: transient, EXT advertised=%d\n",
                     stream, driver.HasExtBufferStorage());
    }
    // Keep small dynamic streams on the 1 GiB handheld. Do not resize texture
    // buffers (attached to texture views) or immutable/persistent storage.
    if (!GLAD_GL_ARB_buffer_storage && !driver.HasBug(DriverBug::VertexArrayOutOfBound) &&
        (target == GL_ARRAY_BUFFER || target == GL_ELEMENT_ARRAY_BUFFER ||
         target == GL_UNIFORM_BUFFER)) {
        const GLsizeiptr initial = (target == GL_ARRAY_BUFFER || expanded) ? 1024 * 1024 : 256 * 1024;
        if (size > initial)
            allocate_size = buffer_size = initial;
    }
#endif
    if (driver.HasBug(DriverBug::VertexArrayOutOfBound) && target == GL_ARRAY_BUFFER) {
        allocate_size *= 2;
    }

    if (GLAD_GL_ARB_buffer_storage) {
        persistent = true;
        coherent = prefer_coherent;
        GLbitfield flags =
            GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | (coherent ? GL_MAP_COHERENT_BIT : 0);
        glBufferStorage(gl_target, allocate_size, nullptr, flags);
        mapped_ptr = static_cast<u8*>(glMapBufferRange(
            gl_target, 0, buffer_size, flags | (coherent ? 0 : GL_MAP_FLUSH_EXPLICIT_BIT)));
    } else {
        glBufferData(gl_target, allocate_size, nullptr, GL_STREAM_DRAW);
    }
}

OGLStreamBuffer::~OGLStreamBuffer() {
    if (persistent) {
        glBindBuffer(gl_target, gl_buffer.handle);
        glUnmapBuffer(gl_target);
    }
    gl_buffer.Release();
}

GLuint OGLStreamBuffer::GetHandle() const {
    return gl_buffer.handle;
}

GLsizeiptr OGLStreamBuffer::GetSize() const {
    return buffer_size;
}

std::tuple<u8*, GLintptr, bool> OGLStreamBuffer::Map(GLsizeiptr size, GLintptr alignment) {
    H36_TIME(map);
#ifdef MONO3DS_H36S
    // A single larger draw still fits: grow the bound stream without changing
    // its GL name. Use the normal wrap path to invalidate previous offsets.
    if (!persistent && size > buffer_size &&
        (gl_target == GL_ARRAY_BUFFER || gl_target == GL_ELEMENT_ARRAY_BUFFER ||
         gl_target == GL_UNIFORM_BUFFER)) {
        while (buffer_size < size)
            buffer_size *= 2;
        glBufferData(gl_target, buffer_size, nullptr, GL_STREAM_DRAW);
        buffer_pos = buffer_size;
    }
#endif
    ASSERT_MSG(size <= buffer_size, "Requested size {} exceeds buffer size {}", size, buffer_size);
    ASSERT(alignment <= buffer_size);
    mapped_size = size;

    if (alignment > 0) {
        buffer_pos = Common::AlignUp<std::size_t>(buffer_pos, alignment);
    }

    bool invalidate = false;
    if (buffer_pos + size > buffer_size) {
        buffer_pos = 0;
        invalidate = true;
    }

    if (invalidate || !persistent) {
#ifdef MONO3DS_H36S
        const auto start = persistent ? H36Timing::Clock::now() : H36Timing::Clock::time_point{};
#endif
        if (persistent)
            glUnmapBuffer(gl_target);
        MICROPROFILE_SCOPE(OpenGL_StreamBuffer);
        GLbitfield flags = GL_MAP_WRITE_BIT | (persistent ? GL_MAP_PERSISTENT_BIT : 0) |
                           (coherent ? GL_MAP_COHERENT_BIT : GL_MAP_FLUSH_EXPLICIT_BIT) |
                           (invalidate ? GL_MAP_INVALIDATE_BUFFER_BIT : GL_MAP_UNSYNCHRONIZED_BIT);
        GLsizeiptr length = buffer_size - buffer_pos;
#ifdef MONO3DS_H36S
        // A nonpersistent mapping is unmapped after each batch. Only request the
        // bytes this batch can write, not the rest of the multi-MiB stream.
        if (!persistent && size > 0) {
            length = size;
            if (PublishOnUnmap(gl_target, persistent, size))
                flags &= ~GL_MAP_FLUSH_EXPLICIT_BIT;
            // Each non-wrapping write uses fresh space in the stream.
            if (!invalidate)
                flags |= GL_MAP_INVALIDATE_RANGE_BIT;
        }
#endif
        mapped_ptr = static_cast<u8*>(glMapBufferRange(gl_target, buffer_pos, length, flags));
        mapped_offset = buffer_pos;
#ifdef MONO3DS_H36S
        if (persistent) {
            auto& t = H36Timing::times;
            auto& wrap = gl_target == GL_ARRAY_BUFFER ? t.vertex_wrap :
                         gl_target == GL_ELEMENT_ARRAY_BUFFER ? t.index_wrap :
                         gl_target == GL_UNIFORM_BUFFER ? t.uniform_wrap : t.lut_wrap;
            wrap.elapsed += H36Timing::Clock::now() - start;
            ++wrap.count;
        }
#endif
    }

    return std::make_tuple(mapped_ptr + buffer_pos - mapped_offset, buffer_pos, invalidate);
}

void OGLStreamBuffer::Unmap(GLsizeiptr size) {
    H36_TIME(unmap);
#ifdef MONO3DS_H36S
    auto& t = H36Timing::times;
    H36Timing::Scope category{gl_target == GL_ARRAY_BUFFER ? t.vertex :
                              gl_target == GL_ELEMENT_ARRAY_BUFFER ? t.index :
                              gl_target == GL_UNIFORM_BUFFER ? t.uniform : t.lut};
#endif
    ASSERT(size <= mapped_size);

    bool flush = !coherent && size > 0;
#ifdef MONO3DS_H36S
    if (PublishOnUnmap(gl_target, persistent, mapped_size))
        flush = false;
#endif
    if (flush) {
        glFlushMappedBufferRange(gl_target, buffer_pos - mapped_offset, size);
    }

    if (!persistent) {
        glUnmapBuffer(gl_target);
    }

    buffer_pos += size;
}

} // namespace OpenGL
