#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

struct DisplaySequenceEntryConfig
{
    char id[ConfigurationLimits::MaxViewIdLength + 1]{};

    bool enabled = true;

    uint32_t durationMs = 0;
};

struct DisplaySequenceConfig
{
    uint8_t entryCount = 5;

    DisplaySequenceEntryConfig entries[
        ConfigurationLimits::MaxDisplaySequenceEntries
    ] =
    {
        { "time",      true, 10000 },
        { "date",      true,  4000 },
        { "indoor",    true,  4000 },
        { "outdoor",   true,  4000 },
        { "scrolling", true,  7000 }
    };
};