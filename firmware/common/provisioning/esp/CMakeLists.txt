# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
idf_component_register(SRCS "esp_store.c" "esp_setup.c" "../store.c"
                       INCLUDE_DIRS "." ".." REQUIRES mbedtls esp_partition esp_hw_support)
