#pragma once

#include "TimeViewConfig.h"
#include "DateViewConfig.h"
#include "TemperatureViewConfig.h"
#include "TextViewConfig.h"
#include "CopyrightViewConfig.h"

#include <array>
#include <cstring>

inline constexpr const char* NormalViewIds[] =
    {"time", "date", "indoor", "outdoor", "text", "humidity", "pressure", "copyright"};
inline constexpr size_t NormalViewCount = sizeof(NormalViewIds) / sizeof(NormalViewIds[0]);
using ViewModes = std::array<ViewMode, NormalViewCount>;

inline size_t normalViewIndex(const char* id)
{
    for (size_t i = 0; i < NormalViewCount; ++i)
        if (std::strcmp(id, NormalViewIds[i]) == 0)
            return i;
    return NormalViewCount;
}

struct WeatherViewConfig
{
    explicit WeatherViewConfig(MatrixColor color) : appearance(color)
    {
        appearance.presentation.overflow = ContentOverflow::Scroll;
    }

    NormalViewAppearanceConfig appearance;
    ViewMode mode = ViewMode::Manual;
    ViewDurationConfig duration{};
};

struct ViewsConfig
{
    TimeViewConfig time;

    DateViewConfig date;

    TemperatureViewConfig indoor
    {
        {MatrixColors::IndoorTemperature},
        true
    };

    TemperatureViewConfig outdoor
    {
        {MatrixColors::OutdoorTemperature},
        true, ViewMode::Auto, {}, TemperatureForeground::outdoor()
    };

    TextViewConfig text;
    WeatherViewConfig humidity{MatrixColors::Cyan};
    WeatherViewConfig pressure{MatrixColors::Yellow};
    CopyrightViewConfig copyright;

    auto appearances()
    {
        return std::array{&time.appearance, &date.appearance, &indoor.appearance,
                          &outdoor.appearance, &text.appearance, &humidity.appearance, &pressure.appearance,
                          &copyright.appearance};
    }
    auto appearances() const
    {
        return std::array{&time.appearance, &date.appearance, &indoor.appearance,
                          &outdoor.appearance, &text.appearance, &humidity.appearance, &pressure.appearance,
                          &copyright.appearance};
    }

    ViewModes modes() const
    {
        return {time.mode, date.mode, indoor.mode, outdoor.mode, text.mode, humidity.mode, pressure.mode,
                copyright.mode};
    }

    void setModes(const ViewModes& modes)
    {
        time.mode = modes[0];
        date.mode = modes[1];
        indoor.mode = modes[2];
        outdoor.mode = modes[3];
        text.mode = modes[4];
        humidity.mode = modes[5];
        pressure.mode = modes[6];
        copyright.mode = modes[7];
    }
};
