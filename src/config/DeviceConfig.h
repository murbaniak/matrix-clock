#pragma once

#include "ConfigurationLimits.h"
#include "LocationConfig.h"

struct DeviceConfig
{
    char name[ConfigurationLimits::MaxDeviceNameLength + 1]
        = "Matrix Clock";
    LocationConfig location;
};