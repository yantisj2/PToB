/* Passive receive only. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#include "boot.h"
#define PTOB_N30_FACTORY_ID ptob_node.id
#define PTOB_N30_GROUP_ID ptob_node.group
#define PTOB_N30_KEY_EPOCH ptob_node.epoch
#define PTOB_N30_GROUP_KEY ptob_node.secret
#define PTOB_N30_LORA_TX_FACTORY UINT64_C(0)
#define PTOB_N30_LORA_ENABLED 1
#define PTOB_W12_FACTORY_ID ptob_node.id
#define PTOB_W12_GROUP_ID ptob_node.group
#define PTOB_W12_KEY_EPOCH ptob_node.epoch
#define PTOB_W12_GROUP_KEY ptob_node.secret
#define PTOB_W12_LORA_TX_FACTORY UINT64_C(0)
#define PTOB_W12_LORA_ENABLED 1
#define PTOB_W12_LORA_CAL_ROOT UINT64_C(0)
#define PTOB_W12_LORA_CAL_EMITTER UINT64_C(0)
#define PTOB_W12_LORA_CAL_NS 0
#ifdef PTOB_TWATCH
#define PTOB_TWATCH_LORA_DYNAMIC_RX 1
#endif
