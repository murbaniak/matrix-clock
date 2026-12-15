#pragma once

#if defined(WOKWI_SIMULATION) && defined(MATRIX_TEMP_COLOUR_FIXTURE)
#include <Arduino.h>
#include "BoardConfig.h"
#include "WeatherData.h"

namespace OutdoorTemperatureFixture
{
    inline WeatherData read(bool enabled, uint32_t epoch, uint64_t now)
    {
        WeatherData sample;
        sample.configurationEpoch = epoch;
        if (enabled && digitalRead(BoardConfig::OUTDOOR_TEMPERATURE_SIM_FAULT) == LOW)
        {
            const int level = analogRead(BoardConfig::OUTDOOR_TEMPERATURE_SIM_LEVEL);
            sample.temperatureCelsius = -20.0f + level * (70.0f / 4095.0f);
            sample.receivedMs = now;
            sample.freshnessMs = 1000;
            sample.status = WeatherStatus::Valid;
        }
        return sample;
    }
}
#endif
