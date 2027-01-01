set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${PROJECT_SOURCE_DIR}/CMakeModules)

# Object library for libretro code (can be linked into both shared lib and tests)
add_library(citra_libretro_common OBJECT
        emu_window/libretro_window.cpp
        emu_window/libretro_window.h
        input/input_factory.cpp
        input/input_factory.h
        input/mouse_tracker.cpp
        input/mouse_tracker.h
        $<$<BOOL:${ENABLE_VULKAN}>: libretro_vk.cpp libretro_vk.h>
        environment.cpp
        environment.h
        core_settings.cpp
        core_settings.h)

target_compile_definitions(citra_libretro_common PRIVATE HAVE_LIBRETRO)
target_link_libraries(citra_libretro_common PRIVATE citra_common citra_core video_core libretro tsl::robin_map)
if(ENABLE_OPENGL)
    target_link_libraries(citra_libretro_common PRIVATE glad)
endif()
if(ENABLE_VULKAN)
    target_link_libraries(citra_libretro_common PRIVATE sirit vulkan-headers vma)
endif()

add_library(citra_libretro SHARED
        citra_libretro.cpp
        citra_libretro.h
        $<TARGET_OBJECTS:citra_libretro_common>)

set_target_properties(citra_libretro PROPERTIES OUTPUT_NAME "azahar_libretro")

create_target_directory_groups(citra_libretro)

if (BSD STREQUAL "NetBSD")
    include(DisablePaxMprotect)
    disable_pax_mprotect(citra_libretro)
endif()

target_link_libraries(citra_common PRIVATE libretro)
target_link_libraries(citra_core PRIVATE libretro)
target_link_libraries(video_core PRIVATE libretro)
target_link_libraries(audio_core PRIVATE libretro)
target_link_libraries(input_common PRIVATE libretro)
target_compile_definitions(citra_common PRIVATE HAVE_LIBRETRO)
target_compile_definitions(citra_core PRIVATE HAVE_LIBRETRO)
target_compile_definitions(video_core PRIVATE HAVE_LIBRETRO)
target_compile_definitions(audio_core PRIVATE HAVE_LIBRETRO)
target_compile_definitions(input_common PRIVATE HAVE_LIBRETRO)

target_link_libraries(citra_libretro PRIVATE citra_common citra_core)
target_link_libraries(citra_libretro PRIVATE Boost::boost dds-ktx libretro tsl::robin_map)
if(ENABLE_VULKAN)
  target_link_libraries(citra_libretro PRIVATE sirit vulkan-headers vma)
endif()
if(ENABLE_OPENGL)
  target_link_libraries(citra_libretro PRIVATE glad)
endif()
target_link_libraries(citra_libretro PRIVATE ${PLATFORM_LIBRARIES} Threads::Threads)
if(DEFINED LIBRETRO_STATIC)
  target_link_libraries(citra_libretro PRIVATE -static-libstdc++)
endif()

set_target_properties(citra_libretro PROPERTIES PREFIX "")
option(MONO3DS_H36S "Build Mono3DS for Batocera A133 (Linux ARM64 GLES)" OFF)
if(MONO3DS_H36S)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64" OR NOT ENABLE_OPENGL)
        message(FATAL_ERROR "The H36S target needs Linux aarch64 and ENABLE_OPENGL")
    endif()
    foreach(target citra_libretro_common citra_libretro)
        target_compile_definitions(${target} PRIVATE USING_GLES MONO3DS_H36S)
    endforeach()
    set_property(SOURCE ../core/core.cpp ../core/hle/kernel/kernel.cpp ../core/arm/dynarmic/arm_dynarmic.cpp ../core/hle/service/hid/hid.cpp ../core/memory.cpp TARGET_DIRECTORY citra_core
                 APPEND PROPERTY COMPILE_DEFINITIONS MONO3DS_H36S)
    set_property(SOURCE ../video_core/shader/generator/glsl_shader_gen.cpp
                 ../video_core/shader/generator/glsl_shader_decompiler.cpp ../video_core/renderer_opengl/gl_rasterizer_cache.cpp ../video_core/renderer_opengl/renderer_opengl.cpp
                 ../video_core/pica/pica_core.cpp
                 ../video_core/renderer_opengl/gl_texture_runtime.cpp
                 ../video_core/renderer_opengl/gl_state.cpp
                 ../video_core/renderer_opengl/gl_stream_buffer.cpp
                 ../video_core/renderer_opengl/gl_shader_manager.cpp
                 ../video_core/renderer_opengl/gl_shader_util.cpp
                 ../video_core/renderer_opengl/gl_rasterizer.cpp TARGET_DIRECTORY video_core
                 APPEND PROPERTY COMPILE_DEFINITIONS MONO3DS_H36S)
    set_target_properties(citra_libretro PROPERTIES OUTPUT_NAME "mono3ds_libretro")
    # Tune the handheld's hot paths without requiring a newer ARM ISA.
    set_property(SOURCE ../video_core/pica/pica_core.cpp
                 ../video_core/pica/output_vertex.cpp ../video_core/pica/primitive_assembly.cpp
                 ../video_core/pica/vertex_loader.cpp ../video_core/pica/shader_unit.cpp
                 ../video_core/shader/shader_jit.cpp ../video_core/rasterizer_accelerated.cpp
                 ../video_core/renderer_opengl/gl_texture_runtime.cpp
                 ../video_core/renderer_opengl/gl_state.cpp
                 ../video_core/renderer_opengl/gl_stream_buffer.cpp
                 ../video_core/renderer_opengl/gl_rasterizer.cpp TARGET_DIRECTORY video_core
                 APPEND PROPERTY COMPILE_OPTIONS -mtune=cortex-a53)
    set_property(SOURCE ../core/memory.cpp TARGET_DIRECTORY citra_core
                 APPEND PROPERTY COMPILE_OPTIONS -mtune=cortex-a53)
endif()
target_compile_definitions(citra_libretro PRIVATE HAVE_LIBRETRO)

if(ANDROID)
  target_compile_definitions(citra_common PRIVATE HAVE_LIBRETRO_VFS)
  target_compile_definitions(citra_core PRIVATE HAVE_LIBRETRO_VFS)
  target_compile_definitions(video_core PRIVATE HAVE_LIBRETRO_VFS)
  target_compile_definitions(citra_libretro_common PRIVATE USING_GLES HAVE_LIBRETRO_VFS)
  target_compile_definitions(citra_libretro PRIVATE USING_GLES HAVE_LIBRETRO_VFS)
  target_link_libraries(citra_common PRIVATE libretro_common)
  target_link_libraries(citra_core PRIVATE libretro_common)
  target_link_libraries(video_core PRIVATE libretro_common)
  target_link_libraries(citra_libretro_common PRIVATE libretro_common)
  target_link_libraries(citra_libretro PRIVATE libretro_common)
  # Link Android log library for __android_log_print
  target_link_libraries(citra_libretro PRIVATE log)
endif()

if(MINGW)
  target_link_libraries(citra_libretro PRIVATE crypt32)
endif()

if(IOS)
  target_compile_definitions(citra_libretro_common PRIVATE IOS)
  target_compile_definitions(citra_libretro PRIVATE IOS)
  target_link_libraries(citra_libretro PRIVATE "-framework CoreFoundation" "-framework Foundation")
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR
    CMAKE_SYSTEM_NAME STREQUAL "iOS" OR
    CMAKE_SYSTEM_NAME STREQUAL "tvOS")
  target_link_libraries(citra_libretro PRIVATE "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/libretro.osx.def")
else()
  target_link_libraries(citra_libretro PRIVATE "-Wl,-Bsymbolic")
endif()

add_custom_target(azahar_libretro DEPENDS citra_libretro)
