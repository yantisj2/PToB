/* Development RC-only binding. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#include "boot.h"
#define PTOB_GNSS_INDICATORS 0
#ifdef PTOB_HV4
#define HV4_BATTERY 0
#define HV4_FAULT_JOURNAL 0
#define HV4_OFFLINE 0
#endif
#define PTOB_N30_ROTATE_CW ptob_node.clockwise
