#pragma once

#include "WiFiConfig.h"
#include "DateTimeConfig.h"
#include "WeatherConfig.h"

struct ServicesConfig
{
    WiFiConfig wifi;

    DateTimeConfig dateTime;

    WeatherConfig weather;
};