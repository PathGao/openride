# PC tests of the sensor hub protocol, the hub logic with stub radios, and the main-side client (docs/SENSOR-HUB.md §8).
# firmware/host_test builds them too.
#   . .toolchain/env.sh
#   cmake -S firmware/sensor-hub/test -B firmware/build/hub-test -G Ninja -DCMAKE_C_COMPILER=clang
#   cmake --build firmware/build/hub-test && ctest --test-dir firmware/build/hub-test
cmake_minimum_required(VERSION 3.20)
project(openride_sensor_hub_test C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()

set(HUB ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(FW ${HUB}/..)
# The parsers come from firmware/core unchanged (one decoder per format); hub.c, the client and the wire codec are ours.
add_library(hub_all STATIC
    ${HUB}/common/hub_frame.c ${HUB}/common/hub_wire.c ${FW}/core/proto/openride/hub/hub.pb.c
    ${HUB}/app/src/hub.c ${HUB}/host/hub_client.c
    ${FW}/core/antp.c ${FW}/core/sensor.c ${FW}/core/radar.c ${FW}/core/sensors.c
    ${FW}/third_party/nanopb/pb_common.c ${FW}/third_party/nanopb/pb_encode.c ${FW}/third_party/nanopb/pb_decode.c)
target_include_directories(hub_all PUBLIC ${HUB}/common ${HUB}/app/src ${HUB}/host
    ${FW}/core ${FW}/core/proto ${FW}/third_party/nanopb ${FW}/host_test)
target_compile_options(hub_all PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers)
if(NOT WIN32)
  target_link_libraries(hub_all PUBLIC m)
endif()

foreach(t frame flow)
  add_executable(test_${t} test_${t}.c)
  target_link_libraries(test_${t} hub_all)
  target_compile_options(test_${t} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  add_test(NAME hub_${t} COMMAND test_${t})
endforeach()
