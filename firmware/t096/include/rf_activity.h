/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
/* The low bits retain the diagnostic off/RX/TX values. The framebuffer
 * adds a bright center on a newly observed event while its color persists. */
enum { R2_RF_DIRECTION_MASK=3, R2_RF_NEW_PACKET=4 };
#define R2_RF_NEW_PACKET_US 24000u
