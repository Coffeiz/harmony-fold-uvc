cmake_minimum_required(VERSION 3.16)
# uvc-probe-cli: PC/macOS UVC descriptor inspector & live capture benchmark.
# uvc-probe-cli：PC/macOS 端 UVC 描述符校验与实卡采集基准工具。
project(uvc_probe_cli VERSION 0.1.0 LANGUAGES CXX)

if(NOT TARGET uvc_core)
  add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../../packages/uvc-core"
    "${CMAKE_CURRENT_BINARY_DIR}/uvc-core")
endif()

add_executable(uvc_probe_cli src/main.cpp)
target_link_libraries(uvc_probe_cli PRIVATE uvc::core)
target_compile_features(uvc_probe_cli PRIVATE cxx_std_17)

if(NOT MSVC)
  target_compile_options(uvc_probe_cli PRIVATE -Wall -Wextra -Werror)
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(LIBUSB QUIET IMPORTED_TARGET libusb-1.0)
  if(TARGET PkgConfig::LIBUSB)
    target_link_libraries(uvc_probe_cli PRIVATE PkgConfig::LIBUSB)
    target_compile_definitions(uvc_probe_cli PRIVATE UVC_PROBE_HAVE_LIBUSB=1)
    message(STATUS "uvc-probe-cli: libusb-1.0 enabled for --live capture")
  endif()
endif()
