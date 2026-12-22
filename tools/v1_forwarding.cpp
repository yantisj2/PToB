// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#include <cassert>

// Host state for the estimated transmitter's actual 20 MHz publication gate.
// A projected local clock may still be readable after forwarding expires.
int main() {
  using namespace v12;
  static_assert(Rc7RadioPhase::MaxAge20 == 10000000);
  Rc7RelayEstimate publisher;
  publisher.valid = true;
  publisher.map.tick = publisher.original20 = 100;
  publisher.map.epoch = 1000000000;
  publisher.origin.issued = publisher.map.epoch;
  publisher.origin.expires = 2000000000;
  publisher.inherited_age_us = 200000;
  const uint64_t end = publisher.original20 + 300000 * 20;
  for (int d = -1; d <= 1; ++d) {
    const uint64_t tick = end + d * 20;
    assert(publisher.map.relative_at(tick) > 0);
    assert(publisher.live(tick) == (d < 0));
  }
  // Fractions of a microsecond round up in the accumulated age.
  assert(!publisher.live(end - 1));
  publisher.inherited_age_us = 0;
  const auto projected = publisher.map.relative_at(end);
  for (int d = -1; d <= 1; ++d) {
    publisher.origin.expires = projected + d;
    assert(publisher.live(end) == (d > 0));
    publisher.origin.expires = 2000000000;
    publisher.origin.issued = projected + d;
    assert(publisher.live(end) == (d <= 0));
    publisher.origin.issued = publisher.map.epoch;
  }
  assert(publisher.live(end));
  assert(publisher.withdraw_time());
  assert(publisher.map.relative_at(end) == projected);
  assert(!publisher.live(end) && !publisher.ready(end));
}
