# 协议共享测试向量

ANDROID 第 16 节「协议一致性」：同一组消息，手机（protoc lite）和码表（nanopb）编出的字节必须相同，双向能解。两端的测试都读这里的文件，不各写一份。

- `*.bin`：一条完整的 `PhoneMsg`（文件名 `phone_` 开头）或 `DeviceMsg`（`device_` 开头）的 protobuf 字节，不含分片头。
- `frag_route_part_mtu23.hex`：`phone_route_part.bin` 按 MTU 23 从序号 0 切成的分片（PROTOCOL §5），一行一片，十六进制。
- 定义在 `android/core/src/test/.../SharedVectorsTest.kt`。改了消息后 `cd android && ./gradlew :core:test -Dopenride.updateVectors=true` 重写文件，同步改下表。
- 固件测试 `firmware/host_test/test_vectors.c`：解每个文件，抽查下表的字段，再编回去，字节与文件相同；分片向量重组后等于 `phone_route_part.bin`。

| 文件 | 内容（未列出的字段为默认值，不出现在字节里） | 测什么 |
|---|---|---|
| `phone_hello.bin` | req 1；hello：link_version 1，platform ANDROID，app_version "0.1.0"，features [NAV, MAP_RASTER, PHONE_MAP_PROVIDER, PHONE_NAV_CONTROL]，max_message 8192 | packed 枚举，64 以上的枚举值 |
| `device_hello.bin` | req 1；device_hello：link_version 1，min_link_version 1，fw_version "fw-v0.1.0"，hw_revision "proto-a"，serial "OR-0001"，features [TIME_SYNC, NAV, MAP_RASTER, COMPRESSION_LZ4, RIDES]，max_message 8192，display 240×320，map_frame_max_bytes 524288，code OK，map_format_major 1，map_style_major 1 | 字段 0 值省略（code） |
| `phone_time_sync.bin` | req 2；time_sync：utc_ms 1796083200123，tz_offset_min -210，tz_name "America/St_Johns" | uint64，sint32 负数 |
| `phone_route_part.bin` | req 0；route_part：route_id 0x9e3779b9，part_index 0，part_count 2，first_point_index 0，first_lat_e6 30274100，first_lon_e6 120155100，delta_lat_e6 [12, -7, 0, -300000]，delta_lon_e6 [-5, 64, 1, 299999]，maneuvers [{index 0, TURN_LEFT, point_index 2, road_name "文三路", distance_from_start_m 1520}, {index 1, ROUNDABOUT, point_index 4, roundabout_exit 3}]，total_distance_m 42195，total_points 400，first_ele_dm -35，delta_ele_dm [1, -2, 0, 64] | packed sint32、嵌套 repeated、UTF-8 中文、proto3 optional、uint32 高位 |
| `phone_nav_state.bin` | req 0；nav_state：ACTIVE，route_id 0x9e3779b9，next_maneuver_index 1，distance_to_next_m 85，current_road "文三路"，next_road "教工路"，remaining_distance_m 40675，remaining_time_s 5400，eta_utc_ms 1796088600000，matched_point_index 3 | |
| `phone_transfer_begin_map_frame.bin` | req 9；transfer_begin：xfer_id 3，MAP_FRAME，total_size 1500，crc32 0xcbf43926，compression NONE，map_frame：frame_id 77，AMAP_SDK，448×448，RGB565_LE，strip LZ4_BLOCK，strip_rows 14，strip_sizes [500, 600, 400]，center (-33.8688000, 151.2093000)，mm_per_pixel 1194，zoom_x100 1650，bearing_x10 3599，captured_utc_ms 1796083200000，night true | oneof 里的嵌套消息，sint32 负坐标 |
| `phone_transfer_chunk.bin` | req 0；transfer_chunk：xfer_id 127，offset 4294967295，data 229 字节 0x00..0xe4 | §6 的 14 字节开销上界：整条 247 − 4 = 243 字节 |
| `phone_set_settings.bin` | req 5；set_settings：base_revision 12，changes：wheel_circumference_mm 0，auto_pause false，language "zh-CN"，map_mode OSM_VECTOR | proto3 optional 为 0/false 时仍要编码 |
| `device_result_conflict.bin` | req 5；result：code CONFLICT，detail "设置已被修改" | |
| `device_live_data.bin` | req 0；live_data：utc_ms 1796083200000，speed_cm_s 0，power_w 250，temperature_dc -55，grade_x10 -123 | optional 0 值编码，没设的 optional 不出现 |
| `device_location.bin` | req 0；device_location：location：utc_ms 1796083200000，position (30.2741000, -120.1551000)，altitude_dm -123，altitude_msl true，h_accuracy_dm 35，speed_cm_s 833，bearing_x10 2700，bearing_valid true，source DEAD_RECKONING，satellites 0 | |
| `frag_route_part_mtu23.hex` | 见上 | 分片头、序号、最后一片长度 |
