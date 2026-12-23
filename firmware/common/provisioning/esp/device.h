/* Runtime P1 binding. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#include "boot.h"
#ifdef PTOB_HV4_GM
#define PTOB_GNSS_INDICATORS 1
#define HV4_BATTERY 1
#define HV4_GM_TX_RESIDUAL_NS 4090
#define HV4_FAULT_JOURNAL 1
#define HV4_OFFLINE 0
#else
#define PTOB_GNSS_INDICATORS 0
#ifdef PTOB_HV4
#define HV4_BATTERY 0
#define HV4_FAULT_JOURNAL 0
#define HV4_OFFLINE 0
#endif
#endif
#define PTOB_N30_ROTATE_CW ptob_node.clockwise
