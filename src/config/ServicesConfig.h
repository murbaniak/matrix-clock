#pragma once

#include "WiFiConfig.h"
#include "DateTimeConfig.h"
#include "PresenceConfig.h"
#include "WeatherConfig.h"

struct ServicesConfig
{
    WiFiConfig wifi;

    DateTimeConfig dateTime;

    PresenceConfig presence;
    WeatherConfig weather;
};