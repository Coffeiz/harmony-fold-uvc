cmake_minimum_required(VERSION 3.16)
# gl-shaders: OpenGL ES 3.0 shader library for the UVC monitor renderer.
# gl-shaders：UVC 显示器渲染器使用的 OpenGL ES 3.0 着色器库。
project(gl_shaders VERSION 0.1.0 LANGUAGES CXX)

# The .glsl files under shaders/ are the single source of truth. At configure
# time they are embedded into a generated C++ header so the renderer can link
# them without runtime file I/O.
# shaders/ 下的 .glsl 文件是唯一事实来源。CMake 配置阶段将其内嵌进生成的 C++
# 头文件，渲染器链接后无需运行时文件 I/O。
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/passthrough.vert" GL_SHADERS_PASSTHROUGH_VERT)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/yuy2_to_rgba.frag" GL_SHADERS_YUY2_TO_RGBA_FRAG)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/pseudo_hdr.frag" GL_SHADERS_PSEUDO_HDR_FRAG)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/crt_scanline.frag" GL_SHADERS_CRT_SCANLINE_FRAG)

set(GL_SHADERS_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/include/gl_shaders/shader_sources.h.in"
  "${GL_SHADERS_GENERATED_DIR}/gl_shaders/shader_sources.h"
  @ONLY)

# Header-only interface library: consumers simply link gl_shaders and include
# <gl_shaders/shader_sources.h>.
# 仅头文件的接口库：使用方直接链接 gl_shaders 并包含
# <gl_shaders/shader_sources.h>。
add_library(gl_shaders INTERFACE)
add_library(gl::shaders ALIAS gl_shaders)
target_include_directories(gl_shaders INTERFACE
  "$<BUILD_INTERFACE:${GL_SHADERS_GENERATED_DIR}>")
target_compile_features(gl_shaders INTERFACE cxx_std_17)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  option(GL_SHADERS_BUILD_TESTS "Build gl-shaders sanity tests / 是否构建着色器自检测试" ON)
else()
  option(GL_SHADERS_BUILD_TESTS "Build gl-shaders sanity tests / 是否构建着色器自检测试" OFF)
endif()

if(GL_SHADERS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
