// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace hv4 {
// US Central under the 2007 rules. Resolve at the UTC instant, including
// the repeated local hour in November. GM7's calendar ends at 2100.
constexpr int16_t central_minutes(uint64_t utc_us) {
    const auto seconds = utc_us / 1000000;
    if (seconds < 1167609600 || seconds >= 4102444800ULL) return INT16_MIN;
    const auto days = seconds / 86400;
    // Years since 2000. Each four-year group begins with a leap year.
    const auto y = ((days - 10957) * 4) / 1461;
    const auto jan = 10957 + y * 365 + (y + 3) / 4;
    const auto march = jan + 59 + (y % 4 == 0);
    const auto sunday = [](uint64_t day) { return day + (10 - day % 7) % 7; };
    const auto start = (sunday(march) + 7) * 86400 + 8 * 3600;
    const auto end = sunday(march + 245) * 86400 + 7 * 3600;
    return seconds >= start && seconds < end ? -300 : -360;
}
}
