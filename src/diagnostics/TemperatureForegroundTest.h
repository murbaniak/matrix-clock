#pragma once

#include "../app/AppEvents.h"
#include "../config/TemperatureForegroundMenu.h"
#include "../graphics/Font5x7.h"
#include "../views/IndoorTemperatureView.h"
#include "../views/OutdoorTemperatureView.h"

namespace TemperatureForegroundTest
{
    inline bool run()
    {
        const ViewsConfig defaults;
        const int expectedIndoor[] = {10, 16, 21, 25, 30};
        const int expectedOutdoor[] = {-10, 5, 22, 28, 35};
        const MatrixColor expectedColors[] = {MatrixColors::Blue, MatrixColors::Cyan,
            MatrixColors::Green, MatrixColors::Yellow, MatrixColors::Red};
        for (size_t i = 0; i < TemperatureForeground::Count; ++i)
            if (defaults.indoor.foreground.anchors[i].tenthsC != 10 * expectedIndoor[i] ||
                defaults.outdoor.foreground.anchors[i].tenthsC != 10 * expectedOutdoor[i] ||
                defaults.indoor.foreground.colorAt(expectedIndoor[i]) != expectedColors[i] ||
                defaults.outdoor.foreground.colorAt(expectedOutdoor[i]) != expectedColors[i])
                return false;

        auto local = defaults.outdoor;
        auto& gradient = local.foreground;
        gradient.temperatureDependent = true;
        gradient.anchors[0].color = {0, 20, 100, 10};
        gradient.anchors[1].color = {90, 50, 40, 100};
        if (gradient.colorAt(-20) != gradient.anchors[0].color ||
            gradient.colorAt(40) != MatrixColors::Red ||
            gradient.colorAt(-2.5f) != MatrixColor{45, 35, 70, 55} ||
            gradient.colorAt(0) != MatrixColor{60, 40, 60, 70})
            return false;

        auto ordering = TemperatureForegroundMenu::Values{gradient, {}};
        if (ordering.set(3, uint32_t{1050}))
            return false; // First anchor cannot equal the second.

        FrameBuffer buffer;
        Graphics graphics(buffer);
        Font5x7 font;
        graphics.setFont(font);
        OutdoorTemperatureView view;
        local.appearance.foregroundBrightness = 128;
        auto sample = WeatherData{};
        sample.status = WeatherStatus::Valid;
        sample.temperatureCelsius = -2.5f;
        const auto send = [&] { view.onEvent(AppEvents::createWeatherChanged(sample)); };
        const auto shows = [&](TemperatureView& target, MatrixColor expected) {
            graphics.clear();
            target.renderFrame(graphics, 0);
            bool visible = false;
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (buffer.data()[i] != MatrixColors::Black)
                {
                    if (buffer.data()[i] != expected)
                        return false;
                    visible = true;
                }
            return visible;
        };

        send();
        const auto computed = gradient.colorAt(sample.temperatureCelsius).scaled(128);
        view.configure(local);
        if (!shows(view, computed))
            return false;
        view.configure(local, TemperatureUnit::Fahrenheit);
        if (!shows(view, computed))
            return false;
        for (const auto status : {WeatherStatus::Stale, WeatherStatus::Unavailable})
        {
            sample.status = status;
            send();
            if (!shows(view, local.appearance.effectiveForeground()))
                return false;
        }
        sample.status = WeatherStatus::Valid;
        send();
        GlobalAppearanceConfig global;
        global.foreground = {MatrixColors::Magenta, 80};
        global.foregroundEnabled = true;
        view.useGlobalAppearance(global, local.appearance);
        if (!shows(view, global.foreground.effectiveColor()))
            return false;
        global.foregroundEnabled = false;
        local.appearance.globalForeground = true;
        view.useGlobalAppearance(global, local.appearance);
        if (!shows(view, global.foreground.effectiveColor()))
            return false;
        local.appearance.globalForeground = false;
        view.useGlobalAppearance(global, local.appearance);
        if (!shows(view, computed))
            return false;
        local.foreground.temperatureDependent = false;
        view.configure(local);
        if (!shows(view, local.appearance.effectiveForeground()))
            return false;

        IndoorTemperatureView indoor;
        auto indoorConfig = defaults.indoor;
        indoorConfig.foreground.temperatureDependent = true;
        indoor.configure(indoorConfig);
        for (const auto invalid : {IndoorTemperatureMeasurement{0, 0, false, true},
                                   IndoorTemperatureMeasurement{0, 0, false, true, true},
                                   IndoorTemperatureMeasurement{}})
        {
            indoor.onEvent(AppEvents::createIndoorTemperatureChanged(invalid));
            if (!shows(indoor, indoorConfig.appearance.effectiveForeground()))
                return false;
        }
        indoor.onEvent(AppEvents::createIndoorTemperatureChanged({0, 0, true, true}));
        return shows(indoor, MatrixColors::Blue);
    }
}
