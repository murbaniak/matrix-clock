#pragma once

#include <cstdint>

inline const char* measurementStatusText(bool enabled, bool available, bool valid,
                                         uint64_t sampleMs, uint32_t staleTimeoutMs, uint64_t nowMs,
                                         bool stale = false)
{
    if (!enabled)
        return "OFF";
    if (!available)
        return "UNAVAILABLE";
    if (stale || ((valid || sampleMs) && nowMs - sampleMs >= staleTimeoutMs))
        return "STALE";
    return valid ? nullptr : "INVALID";
}
