find_package(Threads REQUIRED)

add_executable(uvc_core_tests
  test_main.cpp
  test_descriptor_parser.cpp
  test_frame_assembler.cpp
  test_ring_buffer.cpp
  test_stream_control.cpp)

target_link_libraries(uvc_core_tests PRIVATE uvc_core Threads::Threads)

if(NOT MSVC)
  target_compile_options(uvc_core_tests PRIVATE -Wall -Wextra -Werror)
endif()

add_test(NAME uvc_core_tests COMMAND uvc_core_tests)
