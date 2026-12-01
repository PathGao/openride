# PC build of firmware/core and its unit tests (FIRMWARE §16).
#   . .toolchain/env.sh
#   cmake -S firmware/host_test -B firmware/build/host -G Ninja -DCMAKE_C_COMPILER=clang
#   cmake --build firmware/build/host && ctest --test-dir firmware/build/host
# FIT files are read back with fitdecode when FIT_PYTHON points at a Python that has it.
cmake_minimum_required(VERSION 3.20)
project(openride_core C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/..)
file(GLOB CORE_SRC ${FW}/core/*.c ${FW}/core/proto/openride/link/*.pb.c)
add_library(openride_core STATIC ${CORE_SRC}
    ${FW}/third_party/nanopb/pb_common.c ${FW}/third_party/nanopb/pb_encode.c ${FW}/third_party/nanopb/pb_decode.c)
target_include_directories(openride_core PUBLIC ${FW}/core ${FW}/core/proto ${FW}/third_party/nanopb)
target_compile_options(openride_core PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)
if(NOT WIN32)
  target_link_libraries(openride_core PUBLIC m)
endif()

set(TESTS link frag txq xfer fit csv agents_md nav fusion coach recording geo rec nmea storage mirror sensor light key5 voice audio als brake event status cue ant radar sensors model wifi copro power boot panel)
foreach(t ${TESTS})
  add_executable(test_${t} test_${t}.c)
  target_link_libraries(test_${t} openride_core)
  target_compile_options(test_${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  add_test(NAME ${t} COMMAND test_${t} WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endforeach()
target_sources(test_fusion PRIVATE tunnel_ride.c)   # synthetic tunnel rides, shared with the simulator

# The App writes proto/testdata; nanopb must decode and re-encode it byte for byte (ANDROID §16).
add_executable(test_vectors test_vectors.c)
target_link_libraries(test_vectors openride_core)
target_compile_options(test_vectors PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME vectors COMMAND test_vectors ${FW}/../proto/testdata)

# Mapsforge maps (MAPFORMAT): the real-data part reads a public .map fetched by tools/fetch_testmap.sh and is
# reported as skipped when the file is not there. 22.1555 113.5560 is Taipa, Macau.
if(DEFINED ENV{OPENRIDE_TOOLCHAIN})
  set(MAP_TEST_FILE_DEFAULT $ENV{OPENRIDE_TOOLCHAIN}/maps/macau.map)
else()
  set(MAP_TEST_FILE_DEFAULT ${FW}/../.toolchain/maps/macau.map)
endif()
set(MAP_TEST_FILE ${MAP_TEST_FILE_DEFAULT} CACHE FILEPATH "Public Mapsforge .map for the real-data map test")
add_executable(test_map test_map.c)
target_link_libraries(test_map openride_core)
target_compile_options(test_map PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
add_test(NAME map COMMAND test_map ${MAP_TEST_FILE} 22.1555 113.5560 WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(map PROPERTIES SKIP_RETURN_CODE 77)
add_executable(map_bench map_bench.c)   # host timing for MAPFORMAT §7.5, not a test
target_link_libraries(map_bench openride_core)

set(FIT_PYTHON "" CACHE FILEPATH "Python with fitdecode, for reading FIT files back")
if(FIT_PYTHON)
  add_test(NAME fit_readback COMMAND ${FIT_PYTHON} -I ${CMAKE_CURRENT_SOURCE_DIR}/fit_readback.py ${CMAKE_CURRENT_BINARY_DIR})
  set_tests_properties(fit PROPERTIES FIXTURES_SETUP fit_files)
  set_tests_properties(fit_readback PROPERTIES FIXTURES_REQUIRED fit_files)
endif()

# core/light_table.{c,h} are generated from docs/design/light-animations.json: fail while they are stale.
if(FIT_PYTHON)
  add_test(NAME light_table COMMAND ${FIT_PYTHON} -I ${FW}/tools/gen_light.py --check)
endif()
