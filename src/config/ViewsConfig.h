#pragma once

#include "TimeViewConfig.h"
#include "DateViewConfig.h"
#include "TemperatureViewConfig.h"
#include "ScrollingTextViewConfig.h"

#include <array>
#include <cstring>

inline constexpr const char* NormalViewIds[] = {"time", "date", "indoor", "outdoor", "scrolling"};
inline constexpr size_t NormalViewCount = sizeof(NormalViewIds) / sizeof(NormalViewIds[0]);
using ViewModes = std::array<ViewMode, NormalViewCount>;

inline size_t normalViewIndex(const char* id)
{
    for (size_t i = 0; i < NormalViewCount; ++i)
        if (std::strcmp(id, NormalViewIds[i]) == 0)
            return i;
    return NormalViewCount;
}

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
    ViewModes modes() const
    {
        return {time.mode, date.mode, indoor.mode, outdoor.mode, scrolling.mode};
    }

    void setModes(const ViewModes& modes)
    {
        time.mode = modes[0];
        date.mode = modes[1];
        indoor.mode = modes[2];
        outdoor.mode = modes[3];
        scrolling.mode = modes[4];
    }
};
