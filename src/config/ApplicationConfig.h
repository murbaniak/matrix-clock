#pragma once

#include <cstdint>

#include "ConfigurationLimits.h"
#include "DeviceConfig.h"
#include "ServicesConfig.h"
#include "DisplayConfig.h"

struct ApplicationConfig
{
    uint16_t schemaVersion =
        ConfigurationLimits::SchemaVersion;

    DeviceConfig device;

    ServicesConfig services;

    DisplayConfig display;
};