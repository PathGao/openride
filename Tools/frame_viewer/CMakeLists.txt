# Frame viewer for the dev board's USB screen mirror (FIRMWARE §5.6). Built with the simulator
# (firmware/sim adds this directory); standalone:
#   cmake -S Tools/frame_viewer -B firmware/build/frame_viewer -G Ninja -DCMAKE_C_COMPILER=clang
# Without SDL2 only --check is built.
cmake_minimum_required(VERSION 3.20)
project(frame_viewer C)
set(CMAKE_C_STANDARD 11)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/core)

add_executable(frame_viewer frame_viewer.c ${CORE}/mirror.c)
target_include_directories(frame_viewer PRIVATE ${CORE})
target_compile_options(frame_viewer PRIVATE -Wall -Wextra -Wno-unused-parameter)
find_package(SDL2 CONFIG QUIET)
if(SDL2_FOUND)
  target_compile_definitions(frame_viewer PRIVATE FV_SDL)
  target_link_libraries(frame_viewer SDL2::SDL2)
  add_custom_command(TARGET frame_viewer POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:frame_viewer>)
endif()
