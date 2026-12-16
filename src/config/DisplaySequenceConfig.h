#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"
#include "ViewsConfig.h"

struct DisplaySequenceEntryConfig
{
    char id[ConfigurationLimits::MaxViewIdLength + 1]{};

    uint32_t durationMs = 0;
};

struct DisplaySequenceConfig
{
    inline static constexpr uint32_t DefaultDurationsMs[] = {10000, 4000, 4000, 4000, 7000, 4000, 4000};
    static_assert(sizeof(DefaultDurationsMs) / sizeof(DefaultDurationsMs[0]) == NormalViewCount);
    uint8_t entryCount = NormalViewCount;

    DisplaySequenceEntryConfig entries[
        ConfigurationLimits::MaxDisplaySequenceEntries
    ] =
    {
        { "time",      DefaultDurationsMs[0] },
        { "date",      DefaultDurationsMs[1] },
        { "indoor",    DefaultDurationsMs[2] },
        { "outdoor",   DefaultDurationsMs[3] },
        { "humidity", 0 },
        { "pressure", 0 },
        { "text", DefaultDurationsMs[4] }
    };
};