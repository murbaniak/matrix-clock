#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include "../config/TemperatureUnit.h"
#include "../display/MeasurementFreshness.h"
#include "MeasurementStatusText.h"

inline float temperatureInUnit(float celsius, TemperatureUnit unit)
{
    return unit == TemperatureUnit::Fahrenheit ? celsius * 9.0f / 5.0f + 32.0f : celsius;
}

inline void formatIndoorTemperature(const IndoorTemperatureData& sample, bool enabled,
                                    uint32_t staleTimeoutMs, uint64_t nowMs, TemperatureUnit unit,
                                    char* output, size_t size)
{
    nowMs = MeasurementFreshness::sampleReadTime(sample.monotonicMs, nowMs);
    const auto* status = measurementStatusText(enabled, sample.available,
        sample.valid && std::isfinite(sample.celsius), sample.monotonicMs, staleTimeoutMs, nowMs, sample.stale);
    if (status)
    {
        std::snprintf(output, size, "%s", status);
        return;
    }

    char number[16];
    std::snprintf(number, sizeof(number), "%.2f", static_cast<double>(temperatureInUnit(sample.celsius, unit)));
    auto* end = number + std::strlen(number);
    while (end > number && end[-1] == '0')
        --end;
    if (end > number && end[-1] == '.')
        --end;
    *end = '\0';
    std::snprintf(output, size, "%s\xC2\xB0%c", number, unit == TemperatureUnit::Fahrenheit ? 'F' : 'C');
}
