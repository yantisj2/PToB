/* Standard board pin profiles only. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#include "boot.h"
#define PTOB_W12_FINE_FACTORY ptob_node.id
#define PTOB_W12_FINE_RX_GPIO 16
#define PTOB_W12_FINE_SELECTED 1
#define PTOB_N30_FINE_FACTORY ptob_node.id
#if defined(PTOB_TWATCH)
#define PTOB_N30_FINE_PINS 0
#define PTOB_N30_FINE_RX_GPIO -1
#define PTOB_N30_FINE_TX_GPIO -1
#define PTOB_N30_FINE_RW 0
#define PTOB_N30_FINE_BACKEND 0
#define PTOB_N30_FINE_TRANSLATION80 UINT64_C(0)
#else
#define PTOB_N30_FINE_PINS 1
#ifdef PTOB_CORESE
#define PTOB_N30_FINE_RX_GPIO 6
#define PTOB_N30_FINE_TX_GPIO 7
#else
#define PTOB_N30_FINE_RX_GPIO 4
#define PTOB_N30_FINE_TX_GPIO 5
#endif
#define PTOB_N30_FINE_RW 1
#define PTOB_N30_FINE_BACKEND 1
#define PTOB_N30_FINE_TRANSLATION80 UINT64_C(125440)
#endif
