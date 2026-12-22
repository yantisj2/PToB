#pragma once
#include <cstdint>
#include "ptob_device.h"
namespace v12 {
struct NativeDeviceBinding {uint8_t factory[6];const char* label;uint8_t wire_id;};
inline const NativeDeviceBinding* native_device_binding(){
#ifdef PTOB_ESP_P1
 static const NativeDeviceBinding device{{ptob_node.factory[0],ptob_node.factory[1],
   ptob_node.factory[2],ptob_node.factory[3],ptob_node.factory[4],ptob_node.factory[5]},
   ptob_node.name,0};
 return &device;
#else
 static constexpr NativeDeviceBinding device{PTOB_FACTORY_MAC,PTOB_DEVICE_LABEL,PTOB_LEGACY_WIRE_ID};return &device;
#endif
}
}
