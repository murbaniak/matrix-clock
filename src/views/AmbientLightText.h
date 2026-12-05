#pragma once

#include <cmath>
#include <cstdio>
#include "../services/AmbientLightMeasurement.h"

inline void formatAmbientLight(const AmbientLightMeasurement& sample, bool enabled, uint32_t staleTimeoutMs,
                               uint64_t nowMs, char* output, size_t size)
{
    const char* status = nullptr;
    if (!enabled)
        status = "OFF";
    else if (!sample.available)
        status = "UNAVAILABLE";
    else if ((sample.valid || sample.monotonicMs) && nowMs - sample.monotonicMs >= staleTimeoutMs)
        status = "STALE";
    else if (!sample.valid || !std::isfinite(sample.lux) || sample.lux < 0)
        status = "INVALID";

    if (status)
        std::snprintf(output, size, "%s", status);
    else
        std::snprintf(output, size, "%.1f LX", static_cast<double>(sample.lux));
}
