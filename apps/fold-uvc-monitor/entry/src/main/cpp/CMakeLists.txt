cmake_minimum_required(VERSION 3.16)
project(fold_uvc_monitor)

set(NATIVERENDER_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR})
# apps/fold-uvc-monitor/entry/src/main/cpp -> repo root is six levels up.
# apps/fold-uvc-monitor/entry/src/main/cpp → 仓库根目录为向上六级。
set(MONOREPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../..")

# Reuse platform-agnostic core and shader packages from the monorepo.
# 直接复用 Monorepo 中的平台无关核心库与着色器包。
add_subdirectory("${MONOREPO_ROOT}/packages/uvc-core" "${CMAKE_CURRENT_BINARY_DIR}/uvc-core")
add_subdirectory("${MONOREPO_ROOT}/packages/gl-shaders" "${CMAKE_CURRENT_BINARY_DIR}/gl-shaders")

add_library(fold_uvc_monitor SHARED
  napi_init.cpp
  usb_transfer_loop.cpp
  video_renderer.cpp
  audio_passthrough.cpp
  codec_capability_probe.cpp
)

target_include_directories(fold_uvc_monitor PRIVATE
  ${NATIVERENDER_ROOT_PATH}
)

target_compile_features(fold_uvc_monitor PRIVATE cxx_std_17)
target_compile_options(fold_uvc_monitor PRIVATE -Wall -Wextra)

target_link_libraries(fold_uvc_monitor PUBLIC
  uvc::core
  gl::shaders
  ace_napi.z
  ace_ndk.z
  native_window
  EGL
  GLESv3
  ohaudio
  hilog_ndk.z
  image_source
  pixelmap
  usb_ndk.z
  native_media_codecbase
  native_media_core
)
