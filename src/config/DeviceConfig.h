#pragma once

#include "ConfigurationLimits.h"

struct DeviceConfig
{
    char name[ConfigurationLimits::MaxDeviceNameLength + 1]
        = "Matrix Clock";
};