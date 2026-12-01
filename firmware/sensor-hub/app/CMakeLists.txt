# Sensor hub firmware (docs/SENSOR-HUB.md §5). Build from the sdk-ant west workspace:
#   west build -b nrf54l15dk/nrf54l10/cpuapp firmware/sensor-hub/app
# ANT needs a license key: copy local.conf.example to local.conf (gitignored) and pick the evaluation key there.
cmake_minimum_required(VERSION 3.20.0)

set(LOCAL_CONF ${CMAKE_CURRENT_LIST_DIR}/local.conf)
if(EXISTS ${LOCAL_CONF})
  list(APPEND EXTRA_CONF_FILE ${LOCAL_CONF})
endif()
# Module boards (boards/<module>.overlay + .conf on top of the matching Nordic DK board) come in as
# EXTRA_DTC_OVERLAY_FILE / EXTRA_CONF_FILE from tools/build.sh; sysbuild forwards only those to this image.

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(openride_sensor_hub)

if(NOT CONFIG_ANT_LICENSE_KEY)
  message(FATAL_ERROR "No ANT license key: copy firmware/sensor-hub/app/local.conf.example to local.conf (docs/SENSOR-HUB.md §2)")
endif()

set(HUB ${CMAKE_CURRENT_LIST_DIR}/..)
set(FW ${HUB}/..)
target_sources(app PRIVATE
  src/main.c src/hub.c src/ant_port.c src/ble_port.c
  ${HUB}/common/hub_frame.c ${HUB}/common/hub_wire.c ${FW}/core/proto/openride/hub/hub.pb.c
  # ANT+ page, BLE characteristic and radar decoders: firmware/core unchanged, one decoder per format
  ${FW}/core/antp.c ${FW}/core/sensor.c ${FW}/core/radar.c
  # the project's nanopb runtime, the version the code was generated with (not the SDK's)
  ${FW}/third_party/nanopb/pb_common.c ${FW}/third_party/nanopb/pb_encode.c ${FW}/third_party/nanopb/pb_decode.c)
target_include_directories(app PRIVATE src ${HUB}/common ${FW}/core ${FW}/core/proto ${FW}/third_party/nanopb)
target_compile_definitions(app PRIVATE HUB_SOC="${CONFIG_SOC}")
