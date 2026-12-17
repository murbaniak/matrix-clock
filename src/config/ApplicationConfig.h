#pragma once

#include <cstdint>

#include "ConfigurationLimits.h"
#include "DeviceConfig.h"
#include "ServicesConfig.h"
#include "AmbientLightConfig.h"
#include "PresenceConfig.h"
#include "TemperatureSensorConfig.h"
#include "DisplayConfig.h"
#include "AuxButtonConfig.h"

struct SensorsConfig
{
    AmbientLightConfig ambientLight;
    PresenceConfig presence;
    TemperatureSensorConfig temperature;
};

struct ApplicationConfig
{
    uint16_t schemaVersion =
        ConfigurationLimits::SchemaVersion;

    DeviceConfig device;

    ServicesConfig services;
    SensorsConfig sensors;

    DisplayConfig display;
    AuxButtonConfig aux;
};
