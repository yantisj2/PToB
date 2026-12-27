cmake_minimum_required(VERSION 3.20.0)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
# Fund the GM7 normal+fatal interrupt reserve; bounded crash record uses512B retained RAM.
if(R2_LEGACY_GM_REGRESSION)
 message(FATAL_ERROR "The retired GM5/6 backend is unavailable")
endif()
if(NOT R2_DC_PROFILE AND NOT R2_PC_PROFILE)
 if(DEFINED CONFIG_ISR_STACK_SIZE AND CONFIG_ISR_STACK_SIZE LESS 3072)
  message(FATAL_ERROR "GM7 requires at least3072B ISR stack for bounded fatal capture")
 endif()
 set(CONFIG_ISR_STACK_SIZE 3072 CACHE STRING "GM7 normal and fatal interrupt reserve")
 if(DEFINED CONFIG_EXTRA_EXCEPTION_INFO AND NOT CONFIG_EXTRA_EXCEPTION_INFO)
  message(FATAL_ERROR "GM7 requires fault-entry integer register capture")
 endif()
 set(CONFIG_EXTRA_EXCEPTION_INFO y CACHE STRING "GM7 fault-entry integer registers")
endif()
if(R2_COMMON_IMAGE)
 # Both boards use 1M ACL only. No PHY can be switched to, and passive
 # discovery creates each periodic sync directly by address and SID.
 set(CONFIG_BT_PHY_UPDATE n CACHE STRING "Fixed 1M connections")
 set(CONFIG_BT_CTLR_SYNC_PERIODIC_ADV_LIST n CACHE STRING "Direct periodic sync")
 set(CONFIG_BT_CTLR_SYNC_PERIODIC_CTE_TYPE_FILTERING n CACHE STRING "No direction finding")
endif()
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
# One RC7 application, two runtime roles (GM and RC). USB export is standard.
if(NOT R2_DC_PROFILE AND NOT R2_PC_PROFILE)
 set(R2_RC_PROFILE ON)
endif()
set(R2_USB_SOURCE_STREAM ON)
set(R2_USB_SOF_PROBE ON)
set(R2_USB_REFERENCE_PROBE ON)
project(ptob_t096 VERSION 0.15.540)
if(R2_IMAGE_PROFILE STREQUAL "MESH" AND NOT R2_COMMON_IMAGE)
 message(FATAL_ERROR "MESH requires common storage")
endif()
if(R2_COMMON_IMAGE)
 if(CONFIG_BOARD_T096_R2 AND NOT CONFIG_BT_TICKER_PREFER_START_BEFORE_STOP)
  message(FATAL_ERROR "Common T096 requires ordered scan-window ticker cleanup")
 endif()
 if(NOT R2_IMAGE_PROFILE STREQUAL "MESH" OR R2_PROVISIONING_FIT OR NOT R2_LORA_FIXED500_EXPERIMENT OR NOT R2_LORA_BOOT_RX OR
    NOT R2_LORA_PASSIVE_SLOW OR R2_LORA_BOOT_TX OR NOT R2_LORA_TRANSMITTER_FACTORY STREQUAL "0000000000000000")
  message(FATAL_ERROR "Common mesh requires standard LoRa RX and runtime enrollment")
 endif()
 set(storage_dir "${CMAKE_CURRENT_BINARY_DIR}/../source/shared_provisioning")
 target_sources(app PRIVATE "${storage_dir}/store.c" src/provision.c src/ui_lora_clock.c)
 target_include_directories(app PRIVATE "${storage_dir}")
 target_compile_definitions(app PRIVATE R2_COMMON_IMAGE=1)
elseif(R2_PROVISIONING_FIT)
 # Retain the complete portable core even though this sizing build has no IO backend.
 target_sources(app PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/../source/shared_provisioning/store.c")
 foreach(entry ps_scan ps_lookup ps_replace ps_offset ps_reconcile)
  zephyr_ld_options("-Wl,--undefined=${entry}")
 endforeach()
endif()
if(R2_USB_MINIMAP)
 if(NOT R2_COMMON_IMAGE OR NOT CONFIG_BOARD_HT1 OR R2_HT1_MINIMAP)
  message(FATAL_ERROR "USB chart prototype requires the common HT1 without a static chart")
 endif()
 target_compile_definitions(app PRIVATE R2_USB_MINIMAP=1 R2_HT1_MINIMAP=1)
endif()
if(R2_HT1_MINIMAP)
 if(NOT CONFIG_BOARD_HT1 OR NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/ht1_map_data.h")
  message(FATAL_ERROR "The HT1 minimap requires a generated local map asset")
 endif()
 target_compile_definitions(app PRIVATE R2_HT1_MINIMAP=1)
endif()
if(CONFIG_BOARD_HT1)
 if(R2_DC_PROFILE OR R2_PC_PROFILE OR
    NOT R2_LORA_PASSIVE_SLOW OR NOT R2_LORA_BOOT_RX OR
    (R2_LORA_FIXED500_EXPERIMENT AND NOT R2_IMAGE_PROFILE MATCHES "^(RC|MESH)$"))
  message(FATAL_ERROR "HT1 requires normal GM/RC with LoRa RX boot; Standard LoRa requires RC or common mesh")
 endif()
 target_compile_definitions(app PRIVATE R2_HT1=1)
 if(R2_HT1_SAVER_TRIAL)
  target_compile_definitions(app PRIVATE R2_HT1_SAVER_TRIAL=1)
 endif()
 target_sources(app PRIVATE src/ht1_battery.c src/ht1_motion.c src/ht1_preferences.c)
 target_sources(app PRIVATE src/uc6580_setup.c)
endif()
if(NOT R2_DC_PROFILE AND NOT R2_PC_PROFILE AND
   (CONFIG_BOARD_HT1 OR CONFIG_BOARD_T096_R2))
 target_compile_definitions(app PRIVATE R2_TIMING_DIAGNOSTICS=1)
 # Share the lossless format dictionary within the existing application bounds.
 set(console_formats_source
  "${CMAKE_CURRENT_SOURCE_DIR}/src/gm7_service.c" "${CMAKE_CURRENT_SOURCE_DIR}/src/ble_causal_events.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/main.c" "${CMAKE_CURRENT_SOURCE_DIR}/src/timing_events.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/ui_critical.inc" "${CMAKE_CURRENT_SOURCE_DIR}/src/initiator_diag.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/lora_passive_service.c")
 list(APPEND console_formats_source "${CMAKE_CURRENT_SOURCE_DIR}/src/holdover_service.inc"
   "${CMAKE_CURRENT_SOURCE_DIR}/src/watchdog.c")
 set(console_formats_tool "${CMAKE_CURRENT_SOURCE_DIR}/tools/ht1_console_formats.py")
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${console_formats_source} "${console_formats_tool}")
 execute_process(COMMAND "${Python3_EXECUTABLE}" "${console_formats_tool}" ${console_formats_source}
   "${CMAKE_CURRENT_BINARY_DIR}/ht1_console_formats_data.h" COMMAND_ERROR_IS_FATAL ANY)
 target_compile_definitions(app PRIVATE R2_COMPACT_CONSOLE_FORMATS=1)
endif()
option(R2_RC1_PREFERRED "Prefer a locally discovered RC1 among relay parents" OFF)
if(R2_RC1_PREFERRED AND (NOT R2_IMAGE_PROFILE MATCHES "^(RC|MESH)$" OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "RC1 preference requires a normal RC boot image")
endif()
option(R2_USB_AWAKE_CONTROL "Diagnostic USB PHY awake control; bus suspend still reported" OFF)
if(R2_USB_AWAKE_CONTROL AND (R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "USB awake control requires a normal GM/RC image")
endif()
if(R2_DC_PROFILE OR R2_PC_PROFILE)
 set(R2_GM7_NATIVE OFF)
else()
 set(R2_GM7_NATIVE ON)
endif()
option(R2_LORA_PASSIVE_FAST "Explicit default-off RAM_LAB_4_12 image" OFF)
option(R2_LORA_TX_DIAGNOSTIC "Finite non-timing passive PHY TX diagnostic" OFF)
option(R2_LORA_BW_EXPERIMENT "Finite default-off SF7 bandwidth characterization" OFF)
# Retain the build-system key used by existing common-image tooling.
option(R2_LORA_FIXED500_EXPERIMENT "Standard LoRa LR62, MR, SR and HF" OFF)
if(DEFINED R2_LORA_FIXED500_EVENT_DELAY_NS AND NOT R2_LORA_FIXED500_EVENT_DELAY_NS STREQUAL "0")
 message(FATAL_ERROR "LR62 requires raw event timestamps")
endif()
set(R2_LORA_FIXED500_EVENT_DELAY_NS 0)
if(R2_LORA_FIXED500_EXPERIMENT AND (NOT R2_LORA_PASSIVE_SLOW OR R2_LORA_PASSIVE_FAST OR R2_LORA_BW_EXPERIMENT OR R2_LORA_TX_DIAGNOSTIC OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "Standard LoRa requires slow normal GM/RC without another experiment")
endif()
if(R2_LORA_BW_EXPERIMENT AND ((NOT R2_LORA_PASSIVE_FAST AND NOT R2_LORA_PASSIVE_SLOW) OR R2_LORA_TX_DIAGNOSTIC OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "Bandwidth experiment requires one normal passive schedule without diagnostic TX")
endif()
if(R2_LORA_TX_DIAGNOSTIC AND (NOT R2_LORA_PASSIVE_FAST OR R2_LORA_PASSIVE_SLOW OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "Diagnostic TX requires explicit normal passive fast")
endif()
option(R2_LORA_PASSIVE_SLOW "Production30/120/300, default RX, local TX recovery" OFF)
option(R2_LORA_BOOT_RX "Boot in RX even on the designated transmitter" OFF)
option(R2_LORA_BOOT_TX "Explicit local TX boot default without changing mesh priority" OFF)
if(R2_LORA_BOOT_TX AND (R2_LORA_BOOT_RX OR NOT R2_LORA_PASSIVE_SLOW OR R2_LORA_BW_EXPERIMENT OR R2_LORA_TX_DIAGNOSTIC OR NOT R2_IMAGE_PROFILE STREQUAL "GM" OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "TX boot override requires ordinary passive slow GM without RX override")
endif()
if(R2_LORA_BOOT_RX AND (NOT R2_LORA_PASSIVE_SLOW OR R2_LORA_BW_EXPERIMENT OR R2_LORA_TX_DIAGNOSTIC OR R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "RX boot override requires ordinary passive slow GM/RC")
endif()
if(R2_LORA_PASSIVE_FAST AND R2_LORA_PASSIVE_SLOW)
 message(FATAL_ERROR "Select one passive schedule")
endif()
if((R2_LORA_PASSIVE_FAST OR R2_LORA_PASSIVE_SLOW) AND (R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "Passive lab image requires normal GM/RC")
endif()
if(NOT DEFINED R2_LORA_BACKUP_TRANSMITTER_FACTORY)
 set(R2_LORA_BACKUP_TRANSMITTER_FACTORY "0000000000000000")
endif()
string(LENGTH "${R2_LORA_BACKUP_TRANSMITTER_FACTORY}" R2_LORA_BACKUP_LENGTH)
if(NOT R2_LORA_BACKUP_LENGTH EQUAL 16 OR NOT R2_LORA_BACKUP_TRANSMITTER_FACTORY MATCHES "^[0-9a-f]+$")
 message(FATAL_ERROR "Backup LoRa factory must be16 lowercase hex digits")
endif()
option(R2_CONTROLLER_DIAGNOSTICS "Bounded controller diagnostic canary" OFF)
if(R2_CONTROLLER_DIAGNOSTICS AND (R2_DC_PROFILE OR R2_PC_PROFILE))
 message(FATAL_ERROR "Controller diagnostic canary requires normal GM/RC")
endif()
if(R2_DC_PROFILE AND R2_PC_PROFILE)
 message(FATAL_ERROR "DC and PC are separate images")
endif()
if(NOT DEFINED R2_LORA_TRANSMITTER_FACTORY)
 set(R2_LORA_TRANSMITTER_FACTORY "0000000000000000")
endif()
string(LENGTH "${R2_LORA_TRANSMITTER_FACTORY}" R2_LORA_FACTORY_LENGTH)
if(NOT R2_LORA_FACTORY_LENGTH EQUAL 16 OR NOT R2_LORA_TRANSMITTER_FACTORY MATCHES "^[0-9a-f]+$")
 message(FATAL_ERROR "LoRa transmitter factory must be exactly16 lowercase hex digits")
endif()
if(R2_PC_PROFILE)
 include(cmake/power_control.cmake)
 return()
endif()
if(R2_DC_PROFILE)
 include(cmake/direct_connect.cmake)
 return()
endif()
if(R2_USB_SOURCE_STREAM)
 if(NOT R2_USB_SOF_PROBE)
  message(FATAL_ERROR "USB source evidence requires hardware SOF profile")
 endif()
 target_compile_definitions(app PRIVATE R2_USB_SOURCE_STREAM=1)
 target_sources(app PRIVATE src/usb_source.c)
endif()
if(R2_USB_REFERENCE_PROBE)
 if(NOT R2_RC_PROFILE)
  message(FATAL_ERROR "USB API probe requires the separately reviewed RC profile")
 endif()
 target_sources(app PRIVATE src/usb_reference_interface.c)
endif()
if(R2_USB_SOF_PROBE)
 if(NOT R2_USB_REFERENCE_PROBE)
  message(FATAL_ERROR "Raw SOF probe requires the reviewed USB reference interface")
 endif()
 target_compile_definitions(app PRIVATE R2_USB_SOF_PROBE=1)
 target_sources(app PRIVATE src/usb_sof_probe.c src/usb_sof_observer.c)
endif()
foreach(pair R2_SOURCE_SHA R2_CHILD_COMMIT)
  if(NOT ${pair} MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Use v12_r2/tools/build.py for identity-bound builds")
  endif()
endforeach()
if(NOT EXISTS "${R2_ENROLLMENT_HEADER}")
  message(FATAL_ERROR "Local enrollment header required; never include secrets in public source")
endif()
file(SHA256 "${R2_ENROLLMENT_HEADER}" R2_PRIVATE_CONFIG_SHA)
if(NOT R2_LORA_TRANSMITTER_FACTORY STREQUAL "0000000000000000")
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:lora-tx:${R2_LORA_TRANSMITTER_FACTORY}")
endif()
if(R2_LORA_PASSIVE_FAST)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:lora-passive:RAM_LAB_4_12")
endif()
if(NOT R2_LORA_BACKUP_TRANSMITTER_FACTORY STREQUAL "0000000000000000")
 message(FATAL_ERROR "RAM profile has one designated emitter; automatic backup TX disabled")
endif()
if(R2_LORA_PASSIVE_SLOW)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:lora-passive:RAM_30_120_300")
 target_compile_definitions(app PRIVATE R2_LORA_PASSIVE_SLOW=1 R2_LORA_BACKUP_TRANSMITTER_FACTORY=0x${R2_LORA_BACKUP_TRANSMITTER_FACTORY}ULL)
endif()
if(R2_LORA_TX_DIAGNOSTIC)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:tx-diagnostic:1")
 target_compile_definitions(app PRIVATE R2_LORA_TX_DIAGNOSTIC=1)
endif()
if(R2_LORA_FIXED500_EXPERIMENT)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:LR62_S12_P30_M180")
 target_compile_definitions(app PRIVATE R2_LORA_LR62=1)
 if(CONFIG_BOARD_HT1)
  target_compile_definitions(app PRIVATE R2_LORA_MR_DELAY_NS=51363846 R2_LORA_SR_DELAY_NS=12815636)
 else()
  target_compile_definitions(app PRIVATE R2_LORA_MR_DELAY_NS=51363754 R2_LORA_SR_DELAY_NS=12815634 R2_T096_TIMING_TRIAL=1)
 endif()
 target_compile_definitions(app PRIVATE R2_LORA_DUAL_PROFILE=1 R2_LORA_FIXED500_EXPERIMENT=1 R2_LORA_FIXED500_EVENT_DELAY_NS=${R2_LORA_FIXED500_EVENT_DELAY_NS})
 if(R2_IMAGE_PROFILE MATCHES "^(RC|MESH)$")
  target_compile_definitions(app PRIVATE R2_LORA_FIXED500_RX_REFINEMENT=1)
 endif()
endif()
if(R2_LORA_BW_EXPERIMENT)
 if(R2_LORA_PASSIVE_SLOW)
  string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:bw-experiment:SWEEP_SF7_SLOW30_600S_FIXED16_48")
 else()
  string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:bw-experiment:ABBA_SF7_240S")
 endif()
 target_compile_definitions(app PRIVATE R2_LORA_BW_EXPERIMENT=1)
endif()
file(SHA256 "${PROJECT_BINARY_DIR}/zephyr/.config" R2_KERNEL_CONFIG_SHA)
if(R2_CONTROLLER_DIAGNOSTICS)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:controller-diag:1")
endif()
if(R2_LORA_BOOT_RX)
 target_compile_definitions(app PRIVATE R2_LORA_BOOT_RX=1)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:lora-boot-rx:1")
endif()
if(R2_LORA_BOOT_TX)
 target_compile_definitions(app PRIVATE R2_LORA_BOOT_TX=1)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:lora-boot-tx:1")
endif()
if(R2_USB_AWAKE_CONTROL)
 target_compile_definitions(app PRIVATE R2_USB_AWAKE_CONTROL=1)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:usb-awake-control:1")
endif()
if(R2_RC1_PREFERRED)
 target_compile_definitions(app PRIVATE R2_RC1_PREFERRED=1)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:rc1-preferred:1")
endif()
if(R2_TIMING_CHECKPOINT)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:timing-checkpoint:1")
endif()
option(R2_RC_DIVERSITY "Isolated 32 Hz RC relay cohort" OFF)
if(R2_RC_DIVERSITY)
 if(NOT R2_GM7_NATIVE OR NOT R2_IMAGE_PROFILE STREQUAL "RC")
  message(FATAL_ERROR "RC diversity requires a normal RC image")
 endif()
 target_compile_definitions(app PRIVATE R2_RC_DIVERSITY=1)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:rc-diversity:1")
endif()
if(DEFINED R2_BLE_CHANNEL_MAP)
 string(LENGTH "${R2_BLE_CHANNEL_MAP}" map_length)
 if(NOT R2_GM7_NATIVE OR NOT map_length EQUAL 10 OR NOT R2_BLE_CHANNEL_MAP MATCHES "^[0-9a-f]+$")
  message(FATAL_ERROR "BLE channel classification requires five canonical bytes and a normal GM/RC image")
 endif()
 target_compile_definitions(app PRIVATE R2_BLE_CHANNEL_MAP=0x${R2_BLE_CHANNEL_MAP}ULL)
 string(SHA256 R2_PRIVATE_CONFIG_SHA "${R2_PRIVATE_CONFIG_SHA}:ble-channel-map:${R2_BLE_CHANNEL_MAP}")
endif()
string(SHA256 R2_WATCHDOG_BINDING "${R2_SOURCE_SHA}:${R2_PRIVATE_CONFIG_SHA}:${R2_KERNEL_CONFIG_SHA}")
set(R2_CONTROLLER_DIAGNOSTICS_ENABLED ${R2_CONTROLLER_DIAGNOSTICS})
configure_file(include/build_identity.h.in ${CMAKE_CURRENT_BINARY_DIR}/build_identity.h @ONLY)
target_include_directories(app PRIVATE include ${CMAKE_CURRENT_BINARY_DIR})
target_sources(app PRIVATE src/main.c src/board.c src/console.c src/core.c src/bounded_json.c src/platform.c src/clock.c src/nmea.c src/time_service.c src/gnss.c src/ui_render.c src/ui_service.c src/display.c src/timing_events.c src/initiator_diag.c)
target_sources(app PRIVATE src/precision.c src/capture.c src/radio_capture.c src/radio_audit.c src/rc_boundary.c src/rc_shadow.c protocol/precision_codec.c)
if(R2_GM7_NATIVE AND R2_LORA_FIXED500_EXPERIMENT AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 # Keep generated and module assertion locations independent of the build host.
 get_filename_component(r2_module_root "${ZEPHYR_BASE}/../modules" REALPATH)
 zephyr_compile_options("-fmacro-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=R2_BUILD")
 zephyr_compile_options("-fmacro-prefix-map=${r2_module_root}=PTOB_MODULES")
endif()
if(R2_GM7_NATIVE)
 if(CONFIG_ARM AND NOT CONFIG_BOARD_NRF52_BSIM)
  target_sources(app PRIVATE src/fault_boot.c src/fault_store.c)
  target_compile_definitions(app PRIVATE R2_FAULT_DURABLE=1)
 endif()
 target_sources(app PRIVATE src/ble_causal_events.c)
 target_compile_definitions(app PRIVATE R2_BLE_CAUSAL_EVENTS=1 R2_UI_PARTIAL_JOBS=1)
endif()
if(R2_TIMING_CHECKPOINT)
 if(NOT CONFIG_BOARD_T096_R2 OR NOT R2_GM7_NATIVE OR NOT R2_LORA_PASSIVE_SLOW)
  message(FATAL_ERROR "Timing checkpoints require the commissioned T096 passive-slow layout")
 endif()
 target_sources(app PRIVATE src/timing_checkpoint.c src/ht1_timing_store.c)
 target_compile_definitions(app PRIVATE R2_TIMING_CHECKPOINT=1)
endif()
if(R2_GM7_NATIVE AND CONFIG_ARM)
 target_sources(app PRIVATE src/gm7_snapshot_witness.S)
endif()
if(R2_BOUNDARY_FIELD OR R2_SWITCHABLE_FIELD OR R2_RC_AUTO)
 message(FATAL_ERROR "Retired RC diagnostic profiles are unavailable")
endif()
if(R2_RC_PROFILE)
 target_compile_definitions(app PRIVATE R2_RC_PROFILE=1 R2_SWITCHABLE_FIELD=1)
 if(NOT R2_PC_PROFILE)
  target_compile_definitions(app PRIVATE R2_RC_AGE_SHADOW=1)
 endif()
 if(CONFIG_ARM AND NOT CONFIG_BOARD_NRF52_BSIM)
  target_compile_definitions(app PRIVATE R2_WATCHDOG=1 R2_DISCONNECT_DIAGNOSTICS=1)
  target_sources(app PRIVATE src/watchdog.c src/watchdog_policy.c src/disconnect_diag.c)
  target_include_directories(app PRIVATE ${ZEPHYR_BASE}/subsys/bluetooth/host)
  # Fault-only scalar reader inherits the pinned controller types/configuration.
  target_sources(subsys__bluetooth__controller PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/controller_snapshot.c)
  target_include_directories(subsys__bluetooth__controller PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
 endif()
 set_source_files_properties(src/gm7_service.c PROPERTIES COMPILE_DEFINITIONS R2_NORMAL_BACKEND=1)
 set_source_files_properties(src/rc_dynamic_service.c PROPERTIES COMPILE_DEFINITIONS "R2_DYNAMIC_BACKEND=1;R2_RC_DYNAMIC=1")
 if(CONFIG_ARM AND NOT CONFIG_BOARD_NRF52_BSIM)
  # Bound branch layout in the native RC and console owners within the app slot.
  set_property(SOURCE src/rc_dynamic_service.c src/main.c APPEND PROPERTY
   COMPILE_OPTIONS -fno-reorder-blocks)
 endif()
 set_source_files_properties(src/rc_shadow.c PROPERTIES COMPILE_DEFINITIONS R2_SHADOW_FIELD_MAP=1)
 target_sources(app PRIVATE src/rc_profile_service.c src/rc_dynamic_service.c src/rc_slots.c protocol/rc_dynamic.c)
 target_sources(app PRIVATE src/rc_unicast.c protocol/unicast_time.c)
 zephyr_link_libraries(-Wl,--undefined=r2_uc_contract)
 target_sources(app PRIVATE src/radio_precision.c src/radio_service.c src/relay_precision.c src/relay_service.c protocol/relay_codec.c)
endif()
target_include_directories(app PRIVATE ${ZEPHYR_BASE}/subsys/bluetooth/controller/ll_sw/nordic/hal/nrf5/radio)
# Verify upstream HFCLK handoff and apply the local ticker policy.
include(cmake/usb_ep0_recovery.cmake)
include(cmake/clock_handoff.cmake)
# TinyCrypt is no longer part of the Zephyr manifest. Keep the reviewed
# SHA-256/HMAC implementation pinned independently for our wire protocols.
if(NOT R2_DC_PROFILE)
 set(tiny "${ZEPHYR_TINYCRYPT_MODULE_DIR}/lib")
 target_include_directories(app PRIVATE "${tiny}/include")
 # The precision worker verifies multiple HMACs before each follow-up.
 # Optimize only the pinned SHA transform, retaining all verification.
 if(R2_RC_PROFILE AND NOT R2_PC_PROFILE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set_property(SOURCE "${tiny}/source/sha256.c" APPEND PROPERTY COMPILE_OPTIONS -O3)
 endif()
 target_sources(app PRIVATE "${tiny}/source/utils.c" "${tiny}/source/sha256.c" "${tiny}/source/hmac.c")
endif()
include(cmake/ticker_backport.cmake)
include(cmake/radio_capture.cmake)
include(cmake/precision_schedule.cmake)
include(cmake/controller_diag.cmake)

include(cmake/scan-aux-context.cmake)
include(cmake/usb-cdc-recovery.cmake)
include(cmake/gm7.cmake)
target_compile_options(app PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)

target_compile_definitions(app PRIVATE R2_NATIVE_BLE=1)
target_include_directories(app PRIVATE protocol)
target_sources(app PRIVATE src/diagnostic.c src/health.c protocol/election_policy.c)
# RC8 is a separate secondary estimate. The enrolled factory binding gates startup.
target_compile_definitions(app PRIVATE R2_LORA=1)
target_sources(app PRIVATE protocol/lora_rc8.c src/lora_rc8_policy.c src/lora_source.c src/lora_hw.c)
if(R2_LORA_PASSIVE_FAST OR R2_LORA_PASSIVE_SLOW)
 if(R2_LORA_PASSIVE_FAST)
  target_compile_definitions(app PRIVATE R2_LORA_PASSIVE_FAST=1)
 endif()
 target_sources(app PRIVATE protocol/lora_passive.c src/lora_passive_core.c src/lora_passive_service.c)
 if(R2_LORA_FIXED500_EXPERIMENT)
  target_sources(app PRIVATE src/lora_receiver_watch.c)
  if(NOT CONFIG_BOARD_HT1)
   target_sources(app PRIVATE src/lora_hf_watch.c)
  endif()
 endif()
else()
 target_sources(app PRIVATE src/lora_service.c)
endif()
target_sources(app PRIVATE src/gm7_service.c protocol/network.c protocol/ble_transport.c protocol/authority_codec.c)

configure_file(${R2_ENROLLMENT_HEADER} ${CMAKE_CURRENT_BINARY_DIR}/r2_enrollment.h COPYONLY)

target_sources(app PRIVATE protocol/gm_diagnostics.c protocol/group_join.c protocol/group_auth.c protocol/group_control.c protocol/group_precision.c protocol/role_announcement.c protocol/gnss_diagnostics.c)

target_sources(app PRIVATE src/group_admission.c)

# Generated from the shared registry, display-only.
target_compile_definitions(app PRIVATE PTOB_NAME_REGISTRY=1)

# Keep the precision owners within the fixed application partition. Preserve
# small helper calls instead of duplicating their bodies in the large owners.
set_source_files_properties(src/radio_precision.c src/radio_service.c PROPERTIES
 COMPILE_OPTIONS "-fno-inline-functions-called-once;-fno-inline-small-functions")
# Avoid code duplication in the radio service expiry/publication branches.
set_property(SOURCE src/radio_service.c APPEND PROPERTY COMPILE_OPTIONS
 -fno-tree-dominator-opts -fno-schedule-insns2 -fno-thread-jumps)
# Limit branch duplication in the dynamic RC owner within the same partition.
set_property(SOURCE src/rc_dynamic_service.c APPEND PROPERTY COMPILE_OPTIONS
 -fno-tree-dominator-opts -fno-schedule-insns2 -fno-thread-jumps)

# Keep the radio menus within the existing app partition.
# Preserve renderer helper calls; radio/interrupt compilation is unchanged.
set_source_files_properties(src/ui_render.c PROPERTIES
 COMPILE_OPTIONS "-Oz;-fno-inline;-fno-tree-dominator-opts;-fno-schedule-insns2;-fno-if-conversion")
set_source_files_properties(src/ui_service.c PROPERTIES
 COMPILE_OPTIONS "-fno-inline;-fno-tree-dominator-opts;-fno-tree-vrp;-fno-thread-jumps")
# Keep USB observation capture within the same application boundary by limiting
# display code duplication/layout expansion. Radio and IRQ options are unchanged.
set_property(SOURCE src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS
 -fno-reorder-blocks -fno-tree-tail-merge)
if(R2_USB_MINIMAP AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 # With both loaded and empty map pages, keep GCC's -Oz conditional
 # execution and use priority allocation in this renderer only. Leave
 # the UI worker, checkpoint policy and radio/controller flags alone.
 set_property(SOURCE src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS
  -fira-algorithm=priority -fno-tree-loop-im -fno-tree-vrp)
else()
 set_property(SOURCE src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS
  -fno-if-conversion2 -fno-expensive-optimizations)
endif()
set_property(SOURCE src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS
 -fno-reorder-blocks -fno-tree-tail-merge)
if(CONFIG_BOARD_HT1 AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/ui_service.c src/main.c src/timing_events.c src/timing_checkpoint.c
  src/ht1_timing_store.c APPEND PROPERTY COMPILE_OPTIONS -Oz)
 # HT1's landscape renderer shares more small helpers between its pages.
 # Let the compiler inline those calls for size, without changing radio owners.
 set_property(SOURCE src/ui_render.c src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS -finline)
 set_property(SOURCE src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS -ftree-vrp -fno-ipa-sra)
 # Preserve each owner's native symbols and limit branch duplication so the
 # HT1 saver and PPS output fit within the existing application partition.
 set_property(SOURCE src/lora_passive_service.c src/gm7_service.c src/radio_service.c
  APPEND PROPERTY COMPILE_OPTIONS -fno-reorder-blocks -fno-tracer -fno-schedule-insns2)
 if(R2_LORA_FIXED500_EXPERIMENT)
  set_property(SOURCE src/rc_dynamic_service.c APPEND PROPERTY COMPILE_OPTIONS -Oz)
  # Group the LoRa owner's counters under shared base addresses. Keep the
  # explicit worker stack, unwind tables and separately inspected symbols.
  set_property(SOURCE src/lora_passive_service.c APPEND PROPERTY COMPILE_OPTIONS
   -fno-data-sections -fsection-anchors -fno-inline)
  # Keep diagnostic helpers shared to fit the AUX controller fixes.
  set_property(SOURCE src/diagnostic.c APPEND PROPERTY COMPILE_OPTIONS -fno-inline)
  set_property(SOURCE src/main.c APPEND PROPERTY COMPILE_OPTIONS -fno-jump-tables -fno-tree-tail-merge)
  # Keep large aggregate copies out of duplicated register-transfer paths.
  set_property(SOURCE src/lora_passive_service.c src/radio_service.c src/ble_causal_events.c
   src/rc_dynamic_service.c src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS -fno-tree-sra)
  set_property(SOURCE src/main.c src/ui_render.c src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-optimize-sibling-calls)
  set_property(SOURCE src/lora_hw.c src/lora_passive_service.c src/radio_service.c
   APPEND PROPERTY COMPILE_OPTIONS -fno-optimize-sibling-calls)
  set_property(SOURCE src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-tree-ccp -fno-schedule-insns2)
  set_property(SOURCE src/ble_causal_events.c APPEND PROPERTY COMPILE_OPTIONS -fno-inline-functions-called-once)
  set_property(SOURCE src/ble_causal_events.c APPEND PROPERTY COMPILE_OPTIONS -fno-tree-loop-optimize)
  set_property(SOURCE src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS -fno-inline-small-functions)
  set_property(SOURCE src/lora_hw.c APPEND PROPERTY COMPILE_OPTIONS -fno-reorder-blocks -fno-schedule-insns2)
  set_property(SOURCE src/gm7_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-ipa-modref)
  set_property(SOURCE src/rc_dynamic_service.c APPEND PROPERTY COMPILE_OPTIONS -fira-loop-pressure -fira-region=one)
  # Keep the HT1 relay recovery path inside the existing application region.
  set_property(SOURCE src/ui_render.c src/lora_passive_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-guess-branch-probability)
  set_property(SOURCE src/ui_render.c APPEND PROPERTY COMPILE_OPTIONS -fira-region=one -fira-loop-pressure)
  set_property(SOURCE src/main.c APPEND PROPERTY COMPILE_OPTIONS -fno-if-conversion -fno-if-conversion2)
  set_property(SOURCE src/gm7_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-tree-dominator-opts)
 endif()
endif()
# Bound branch duplication in the console owner while retaining all controls.
set_property(SOURCE src/main.c APPEND PROPERTY COMPILE_OPTIONS
 -fno-tree-dominator-opts -fno-thread-jumps)

# Size the field diagnostic build without expanding its flash allocation.
if(R2_TIMING_CHECKPOINT AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/rc_dynamic_service.c src/bounded_json.c src/diagnostic.c
  src/initiator_diag.c APPEND PROPERTY COMPILE_OPTIONS -Oz)
endif()

# Keep the T096 Fixed500 RC additions within the application partition.
# The protocol and diagnostics helpers can be sized at link time.
if(R2_LORA_FIXED500_EXPERIMENT AND R2_IMAGE_PROFILE MATCHES "^(RC|MESH)$" AND NOT CONFIG_BOARD_HT1
   AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/ui_service.c src/main.c src/timing_events.c src/timing_checkpoint.c
  src/ht1_timing_store.c APPEND PROPERTY COMPILE_OPTIONS -Oz)
endif()

# Keep the four-profile owner within its linked text budget. Group related
# counters under common base addresses without changing the radio schedule.
if(R2_LORA_FIXED500_EXPERIMENT AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 if(CONFIG_BOARD_HT1)
  set_property(SOURCE src/lora_passive_service.c APPEND PROPERTY COMPILE_OPTIONS
   -fno-data-sections -fsection-anchors -finline -fno-tree-fre -fno-tree-ccp -fno-tree-tail-merge)
  set_property(SOURCE src/diagnostic.c src/lora_hw.c APPEND PROPERTY COMPILE_OPTIONS
   -fno-data-sections -fsection-anchors)
 else()
  set_property(SOURCE src/lora_passive_service.c APPEND PROPERTY COMPILE_OPTIONS
   -fno-tree-sra -fno-reorder-blocks -fno-schedule-insns2
   -fno-data-sections -fsection-anchors -fno-guess-branch-probability)
 endif()
endif()

# Share link-time sizing across Fixed500 GM and RC images. Keep audited owners
# and the physical receiver watch visible to the native image inspection.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND
   (CONFIG_BOARD_HT1 OR
    (R2_LORA_FIXED500_EXPERIMENT AND (CONFIG_BOARD_HT1 OR R2_IMAGE_PROFILE MATCHES "^(GM|RC|MESH)$"))))
 # Optimize application code for the existing flash partition. The SDK,
 # interrupt reservations and physical memory boundaries remain unchanged.
 target_compile_options(app PRIVATE $<$<COMPILE_LANGUAGE:C>:-Oz>)
 set(r2_fixed_objects main ui_service ui_render display lora_passive_service
  lora_hw lora_hf_watch rc_dynamic_service radio_capture ble_causal_events radio_service
  radio_audit gm7_service watchdog fault_boot fault_store
  lora_receiver_watch)
 # Keep linker alignment sorting and unused-section collection for LTO output.
 zephyr_ld_options(-Oz -flto-partition=one -fdata-sections -ffunction-sections)
 get_target_property(r2_sources app SOURCES)
 foreach(unit IN LISTS r2_sources)
  get_filename_component(name "${unit}" NAME_WE)
  if(unit MATCHES "^(protocol|src)/.*[.]c$" AND NOT name IN_LIST r2_fixed_objects)
   set_property(SOURCE "${unit}" APPEND PROPERTY COMPILE_OPTIONS -fno-schedule-insns2 -fno-reorder-blocks -flto=auto -ffat-lto-objects)
  endif()
 endforeach()
endif()
if((CONFIG_BOARD_HT1 OR R2_COMMON_IMAGE) AND R2_LORA_FIXED500_EXPERIMENT AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 foreach(lib kernel subsys__bluetooth__host zephyr)
  target_compile_options(${lib} PRIVATE $<$<COMPILE_LANGUAGE:C>:-flto=auto;-ffat-lto-objects>)
 endforeach()
endif()
if(R2_COMMON_IMAGE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 # Keep setup inside the card's existing envelope without reducing any stacks.
 foreach(lib drivers__usb__device drivers__usb__common__nrf_usbd_common drivers__flash drivers__gpio drivers__pwm drivers__spi
             drivers__serial drivers__hwinfo drivers__pinctrl drivers__retained_mem
             drivers__entropy drivers__watchdog drivers__clock_control drivers__timer nrfx)
  target_compile_options(${lib} PRIVATE $<$<COMPILE_LANGUAGE:C>:-flto=auto;-ffat-lto-objects>)
 endforeach()
endif()

# Keep both UI objects separately inspectable. Permit size-directed inlining
# within each translation unit, as on HT1. No radio or controller flag changes.
if(R2_COMMON_IMAGE AND CONFIG_BOARD_T096_R2 AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/ui_render.c src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS -finline)
 set_property(SOURCE src/ui_service.c APPEND PROPERTY COMPILE_OPTIONS
  -ftree-vrp -fno-ipa-sra -fno-optimize-sibling-calls -fno-tree-ccp -fno-schedule-insns2)
endif()

# Group the dynamic receiver's local data so GCC can address neighbouring
# counters with one base register. Keep function sections, unwind metadata
# and explicit sections (including the owner stack) intact.
if(R2_COMMON_IMAGE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/rc_dynamic_service.c APPEND PROPERTY COMPILE_OPTIONS
  -fno-data-sections -fsection-anchors)
endif()

# Fit both common images while retaining separate, inspectable mesh objects.
# Share base addresses for radio counters as for the dynamic receiver above.
if(R2_COMMON_IMAGE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
 set_property(SOURCE src/radio_service.c APPEND PROPERTY COMPILE_OPTIONS
  -fno-data-sections -fsection-anchors -fno-reorder-blocks)
 set_property(SOURCE src/rc_dynamic_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-tree-tail-merge)
 if(CONFIG_BOARD_HT1)
  set_property(SOURCE src/radio_service.c APPEND PROPERTY COMPILE_OPTIONS -fno-inline)
  set_property(SOURCE src/radio_service.c src/gm7_service.c APPEND PROPERTY COMPILE_OPTIONS
   -fno-guess-branch-probability)
 endif()
endif()
