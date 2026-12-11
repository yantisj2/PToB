// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "native_direct.hpp"

namespace v12 {
// N30 has no legacy direct-ACL admission or credential loader. Shared
// transport still consults the owner state. G1 JOIN has its own owner.
void direct_host_poll() {}
void direct_host_reset() {}
void direct_stop() {}
DirectStatus direct_status() { return {}; }
}
