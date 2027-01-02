#pragma once

#include "AmbientLightData.h"
#include "IndoorTemperatureData.h"
#include "PresenceData.h"
#include "WeatherData.h"

struct TelemetrySnapshot
{
    WeatherData weather{};
    AmbientLightData ambientLight{};
    PresenceData presence{};
    IndoorTemperatureData indoorTemperature{};
};
