#pragma once

#include <cmath>
#include <cstdio>
#include "../display/MeasurementFreshness.h"
#include "MeasurementStatusText.h"

inline void formatAmbientLight(const AmbientLightData& sample, bool enabled, uint32_t staleTimeoutMs,
                               uint64_t nowMs, char* output, size_t size)
{
    const auto* status = measurementStatusText(enabled, sample.available,
        sample.valid && std::isfinite(sample.lux) && sample.lux >= 0,
        sample.monotonicMs, staleTimeoutMs, MeasurementFreshness::ambientReadTime(sample, nowMs), sample.stale);

    if (status)
        std::snprintf(output, size, "%s", status);
    else
        std::snprintf(output, size, "%.1f LX", static_cast<double>(sample.lux));
}
