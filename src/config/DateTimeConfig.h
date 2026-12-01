#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

struct DateTimeConfig
{
    char timezone[
        ConfigurationLimits::MaxTimezoneLength + 1
    ] = "CET-1CEST,M3.5.0,M10.5.0/3";

    char ntpServers[
        ConfigurationLimits::MaxNtpServers
    ][
        ConfigurationLimits::MaxNtpServerLength + 1
    ] =
    {
        "ch.pool.ntp.org",
        "pool.ntp.org",
        "time.google.com"
    };

    uint32_t syncIntervalMs = 3600000;
};