cmake_minimum_required(VERSION 3.16)
# uvc-core: platform-agnostic C++17 UVC/UAC parsing and frame pipeline.
# uvc-core：平台无关的 C++17 UVC/UAC 解析与帧管线。
project(uvc_core VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  option(UVC_CORE_BUILD_TESTS "Build uvc-core unit tests / 是否构建单元测试" ON)
else()
  option(UVC_CORE_BUILD_TESTS "Build uvc-core unit tests / 是否构建单元测试" OFF)
endif()

add_library(uvc_core STATIC
  src/descriptor_parser.cpp
  src/frame_assembler.cpp
  src/stream_control.cpp)
add_library(uvc::core ALIAS uvc_core)

target_include_directories(uvc_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(uvc_core PUBLIC cxx_std_17)

if(NOT MSVC)
  target_compile_options(uvc_core PRIVATE -Wall -Wextra)
endif()

if(UVC_CORE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
