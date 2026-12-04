#pragma once

#include "TimeViewConfig.h"
#include "DateViewConfig.h"
#include "TemperatureViewConfig.h"
#include "ScrollingTextViewConfig.h"

struct ViewsConfig
{
    TimeViewConfig time;

    DateViewConfig date;

    TemperatureViewConfig indoor
    {
        {MatrixColors::IndoorTemperature},
        TemperatureUnit::Celsius,
        true
    };

    TemperatureViewConfig outdoor
    {
        {MatrixColors::OutdoorTemperature},
        TemperatureUnit::Celsius,
        true
    };

    ScrollingTextViewConfig scrolling;
};