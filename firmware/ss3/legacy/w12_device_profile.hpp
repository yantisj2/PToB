#pragma once
#include <cstdint>
#include <cstring>
#include "ptob_device.h"
namespace w12_device {
struct Profile {uint8_t factory[6];unsigned peer;const char* name;bool gps_inputs;};
inline const Profile* find(const uint8_t factory[6]) {
#ifdef PTOB_ESP_P1
 static const Profile device{{ptob_node.factory[0],ptob_node.factory[1],ptob_node.factory[2],
   ptob_node.factory[3],ptob_node.factory[4],ptob_node.factory[5]},0,ptob_node.name,false};
#else
 static constexpr Profile device{PTOB_FACTORY_MAC,PTOB_LEGACY_WIRE_ID,PTOB_DEVICE_LABEL,false};
#endif
 return !std::memcmp(factory,device.factory,6)?&device:nullptr;
}
}
