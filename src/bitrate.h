#pragma once
#include <algorithm>
#include <cstdint>
namespace vl {
// Slow increase, immediate reduction on decoder/queue trouble. No estimation of available network bandwidth.
inline int nextBitrate(int rate, int minimum, int maximum, uint32_t drops, uint32_t errors, int &healthy) {
    if (errors || drops >= 3) { healthy = 0; return std::max(minimum, rate * 3 / 4); }
    if (drops) { healthy = 0; return rate; }
    if (++healthy < 3) return rate;
    healthy = 0; return std::min(maximum, rate + std::max(100000, rate / 10));
}
}
