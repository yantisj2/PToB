#pragma once
#include <cstdint>
#include <cstring>
#include "ptob_device.h"
#ifndef PTOB_GNSS_INDICATORS
#define PTOB_GNSS_INDICATORS 0
#endif
#ifdef W12_GNSS_VERIFIED_INPUTS
static_assert(PTOB_GNSS_INDICATORS==W12_GNSS_VERIFIED_INPUTS,"GNSS capability differs from the bound device header");
#endif
namespace w12_device {
struct Profile {uint8_t factory[6];unsigned peer;const char* name;bool gps_inputs;};
inline const Profile* find(const uint8_t factory[6]) {
#ifdef PTOB_ESP_P1
 static const Profile device{{ptob_node.factory[0],ptob_node.factory[1],ptob_node.factory[2],
   ptob_node.factory[3],ptob_node.factory[4],ptob_node.factory[5]},0,ptob_node.name,bool(PTOB_GNSS_INDICATORS)};
#else
 static constexpr Profile device{PTOB_FACTORY_MAC,PTOB_LEGACY_WIRE_ID,PTOB_DEVICE_LABEL,bool(PTOB_GNSS_INDICATORS)};
#endif
 return !std::memcmp(factory,device.factory,6)?&device:nullptr;
}
inline bool display_permitted(const uint8_t factory[6],int board) {
 const auto* device=find(factory);
#ifdef PTOB_HV4
 return device&&board==4;
#else
 return device&&(board==2||(board==12&&device->gps_inputs));
#endif
}
}
