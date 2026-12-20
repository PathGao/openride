# PC simulator: the device UI (firmware/ui) and core on SDL2, FIRMWARE §5.6.
#   . .toolchain/env.sh
#   cmake -S firmware/sim -B firmware/build/sim -G Ninja -DCMAKE_C_COMPILER=clang
#   cmake --build firmware/build/sim && ctest --test-dir firmware/build/sim
#   cmake --build firmware/build/sim --target screenshots   (every page as PNG into firmware/sim/screenshots)
#   firmware/build/sim/openride_sim.exe --replay firmware/sim/replay/synthetic (window, keyboard = 4 keys)
#   firmware/build/sim/frame_viewer/frame_viewer.exe COM5 (the dev board's screen over USB)
# LVGL is the SDK's copy (external/lvgl_v9, 9.4.0) so the simulator and the device run the same version.
cmake_minimum_required(VERSION 3.20)
project(openride_sim C)
set(CMAKE_C_STANDARD 11)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/..)
if(DEFINED ENV{OPENRIDE_TOOLCHAIN})
  set(TC_DEFAULT $ENV{OPENRIDE_TOOLCHAIN})
else()
  set(TC_DEFAULT ${FW}/../.toolchain)
endif()
set(SIFLI_SDK ${TC_DEFAULT}/sifli/SiFli-SDK CACHE PATH "SiFli SDK checkout")
set(LVGL_DIR ${SIFLI_SDK}/external/lvgl_v9)
set(CJSON_DIR ${SIFLI_SDK}/external/cJSON-1.7.17)
find_package(SDL2 REQUIRED CONFIG)

file(GLOB_RECURSE LVGL_SRC ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SRC})
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${FW}/ui ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE OPENRIDE_SDL)
target_link_libraries(lvgl PUBLIC SDL2::SDL2)
target_compile_options(lvgl PRIVATE -w)

set(HUB ${FW}/sensor-hub)
option(OPENRIDE_BLE_SENSORS_57X "BLE sensors on the 57X; the sensor hub gets ANT+ only (FIRMWARE §8.1)" OFF)
file(GLOB CORE_SRC ${FW}/core/*.c ${FW}/core/proto/openride/link/*.pb.c ${FW}/core/proto/openride/hub/*.pb.c)
add_library(core STATIC ${CORE_SRC} ${HUB}/common/hub_frame.c ${HUB}/common/hub_wire.c ${HUB}/host/hub_client.c
    ${FW}/third_party/nanopb/pb_common.c ${FW}/third_party/nanopb/pb_encode.c ${FW}/third_party/nanopb/pb_decode.c)
target_include_directories(core PUBLIC ${FW}/core ${FW}/core/proto ${FW}/third_party/nanopb ${HUB}/common ${HUB}/host)
if(OPENRIDE_BLE_SENSORS_57X)
  target_compile_definitions(core PUBLIC OPENRIDE_BLE_SENSORS_57X)
endif()
if(NOT WIN32)
  target_link_libraries(core PUBLIC m)
endif()

file(GLOB UI_SRC ${FW}/ui/*.c ${FW}/ui/fonts/*.c ${FW}/ui/fonts/wvga/*.c)
add_library(ui STATIC ${UI_SRC} ${FW}/hal/hal_compose_sw.c ${CJSON_DIR}/cJSON.c)
target_include_directories(ui PUBLIC ${FW}/ui ${FW}/hal ${CJSON_DIR})
target_link_libraries(ui PUBLIC lvgl core)
target_compile_definitions(ui PUBLIC OPENRIDE_WVGA)
target_compile_options(ui PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)

set(SIM_MAP_WORK_MIB 12 CACHE STRING "Vector map workspace including the 3 MiB tile buffer")
if(NOT SIM_MAP_WORK_MIB MATCHES "^[1-9][0-9]*$" OR SIM_MAP_WORK_MIB LESS 4 OR SIM_MAP_WORK_MIB GREATER 256)
  message(FATAL_ERROR "SIM_MAP_WORK_MIB must be 4..256")
endif()
set(SIM_MAP_FILE ${TC_DEFAULT}/maps/macau.map CACHE FILEPATH "Mapsforge .map for the OSM map pages (tools/fetch_testmap.sh)")
add_executable(openride_sim main.c sim_world.c sim_replay.c sim_light.c sim_map.c ${FW}/host_test/tunnel_ride.c)
target_link_libraries(openride_sim ui)
target_include_directories(openride_sim PRIVATE ${FW}/host_test)
target_compile_definitions(openride_sim PRIVATE SDL_MAIN_HANDLED
    SIM_MAP_WORK_MIB=${SIM_MAP_WORK_MIB} FONT_DIR="${FW}/ui/fonts" SIM_MAP_FILE="${SIM_MAP_FILE}")
target_compile_options(openride_sim PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
add_custom_command(TARGET openride_sim POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:openride_sim>)

add_executable(test_ui test_ui.c sim_world.c)
target_link_libraries(test_ui ui)
target_include_directories(test_ui PRIVATE ${FW}/host_test)
target_compile_definitions(test_ui PRIVATE SDL_MAIN_HANDLED FONT_DIR="${FW}/ui/fonts")

enable_testing()
add_test(NAME ui_480x800 COMMAND test_ui --size 480x800)
add_test(NAME shots_480x800 COMMAND openride_sim --size 480x800 --shots ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800)
add_test(NAME replay_480x800 COMMAND openride_sim --size 480x800 --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/synthetic --headless
    --shots ${CMAKE_CURRENT_BINARY_DIR}/replay_480x800)
add_test(NAME ui COMMAND test_ui)
add_test(NAME ui_320x480 COMMAND test_ui --size 320x480)
add_test(NAME shots COMMAND openride_sim --shots ${CMAKE_CURRENT_BINARY_DIR}/shots)
add_test(NAME shots_320x480 COMMAND openride_sim --size 320x480 --shots ${CMAKE_CURRENT_BINARY_DIR}/shots_320x480)
add_test(NAME replay COMMAND openride_sim --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/synthetic --headless
    --shots ${CMAKE_CURRENT_BINARY_DIR}/replay)
add_test(NAME replay_tunnel COMMAND openride_sim --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/tunnel --headless --tunnel
    --shots ${CMAKE_CURRENT_BINARY_DIR}/replay_tunnel)
add_test(NAME replay_320x480 COMMAND openride_sim --size 320x480 --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/synthetic --headless
    --shots ${CMAKE_CURRENT_BINARY_DIR}/replay_320x480)

# The committed review screenshots: mockup pages from the fixtures, plus snapshots of the synthetic replay, for the
# 2.8" 240x320 panel (screenshots/) and the 3.5" 320x480 one (screenshots/320x480/).
set(SHOTS ${CMAKE_CURRENT_SOURCE_DIR}/screenshots)
add_custom_target(screenshots
    COMMAND openride_sim --shots ${SHOTS}
    COMMAND openride_sim --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/synthetic --headless --shots ${SHOTS}
    COMMAND openride_sim --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/tunnel --headless --tunnel --shots ${SHOTS}
    COMMAND openride_sim --size 320x480 --shots ${SHOTS}/320x480
    COMMAND openride_sim --size 320x480 --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/synthetic --headless --shots ${SHOTS}/320x480
    COMMAND openride_sim --size 320x480 --replay ${CMAKE_CURRENT_SOURCE_DIR}/replay/tunnel --headless --tunnel --shots ${SHOTS}/320x480
    COMMAND openride_sim --size 480x800 --shots ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800/10-climb.png
        ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800/24-map-osm-day.png
        ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800/39-data-4-turn.png
        ${CMAKE_CURRENT_BINARY_DIR}/shots_480x800/40-data-4-turn-night.png
        ${SHOTS}/480x800/
    DEPENDS openride_sim)

# Tools/frame_viewer decodes the board's USB mirror stream; the simulator writes a sample of it (all pages).
add_subdirectory(${FW}/../Tools/frame_viewer ${CMAKE_CURRENT_BINARY_DIR}/frame_viewer)
add_test(NAME mirror_sample COMMAND openride_sim --shots ${CMAKE_CURRENT_BINARY_DIR}/mirror_shots
    --mirror ${CMAKE_CURRENT_BINARY_DIR}/mirror)
add_test(NAME frame_viewer COMMAND frame_viewer --check ${CMAKE_CURRENT_BINARY_DIR}/mirror/stream.bin
    ${CMAKE_CURRENT_BINARY_DIR}/mirror/screen.rgb565)
set_tests_properties(mirror_sample PROPERTIES FIXTURES_SETUP mirror)
set_tests_properties(frame_viewer PROPERTIES FIXTURES_REQUIRED mirror)
