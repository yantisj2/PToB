# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
if(NOT CONFIG_PARTITION_TABLE_CUSTOM)
  message(FATAL_ERROR "The P1 development image needs a dedicated configuration partition")
endif()
idf_component_optional_requires(PRIVATE esp_partition)
target_sources(${COMPONENT_LIB} PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/boot.c"
  "${CMAKE_CURRENT_LIST_DIR}/esp_setup.c"
  "${CMAKE_CURRENT_LIST_DIR}/esp_store.c"
  "${CMAKE_CURRENT_LIST_DIR}/../store.c")
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/..")
target_compile_definitions(${COMPONENT_LIB} PRIVATE PTOB_ESP_P1=1)
