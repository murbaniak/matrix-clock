#pragma once

#include "WiFiConfig.h"
#include "DateTimeConfig.h"
#include "AmbientLightConfig.h"
#include "PresenceConfig.h"

struct ServicesConfig
{
    WiFiConfig wifi;

    DateTimeConfig dateTime;

    AmbientLightConfig ambientLight;

    PresenceConfig presence;
};