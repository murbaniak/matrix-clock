#pragma once

#include "../display/AutomaticBrightness.h"
#include "../display/BrightnessController.h"

#include <cmath>

namespace AutomaticBrightnessTest
{
    inline bool run()
    {
        using State = AutomaticBrightness::State;
        BrightnessConfig config;
        constexpr uint8_t expected[] = {1, 2, 4, 6, 10, 15, 25, 45, 70, 100};
        constexpr float lux[] = {0, 1, 5, 10, 25, 50, 100, 250, 500, 1000};
        if (config.curvePointCount != 10)
            return false;
        for (uint8_t i = 0; i < config.curvePointCount; ++i)
            if (AutomaticBrightness::curvePercent(config, lux[i]) != expected[i])
                return false;
        const float halfway = std::sqrt(51.0f * 101.0f) - 1.0f;
        if (std::fabs(AutomaticBrightness::curvePercent(config, halfway) - 20) > 0.001f ||
            AutomaticBrightness::curvePercent(config, 5000) != 100)
            return false;

        AutomaticBrightness control;
        control.configure(config, 3000);
        control.setCorrection(200);
        control.update(10);
        if (control.state() != State::Waiting || control.target() != 51)
            return false;
        control.observe({10, 0, true, true}, 10);
        control.update(10);
        if (control.state() != State::Tracking || control.target() != 5)
            return false;
        control.observe({1010, 100, true, true}, 1010);
        control.update(1010);
        const float roseTo = 100.0f * (1.0f - std::exp(-0.5f));
        if (std::fabs(control.filteredLux() - roseTo) > 0.001f)
            return false;
        control.observe({1010, 100, true, true}, 1100);
        control.update(1100);
        if (std::fabs(control.filteredLux() - roseTo) > 0.001f)
            return false;
        control.observe({1510, 0, true, true}, 1510);
        control.update(1510);
        if (std::fabs(control.filteredLux() - roseTo * std::exp(-0.1f)) > 0.001f)
            return false;
        const auto accepted = control.target();
        control.observe({1510, 0, false, true}, 1600);
        control.update(1600);
        if (control.state() != State::Hold || control.target() != accepted)
            return false;
        control.setCorrection(100);
        control.update(1600);
        if (control.target() >= accepted)
            return false;
        control.update(4510);
        if (control.state() != State::Fallback || control.target() != 51)
            return false;
        control.setCorrection(200);
        control.update(4600);
        if (control.target() != 51)
            return false;
        control.observe({4600, 1000, true, true}, 4600);
        control.update(4600);
        if (control.state() != State::Tracking || control.filteredLux() != 1000 || control.target() != 255)
            return false;
        control.observe({4600, 1000, false, false}, 4610);
        control.update(4610);
        if (control.state() != State::Fallback || control.target() != 51)
            return false;

        AutomaticBrightness wrapped;
        constexpr uint64_t beforeWrap = UINT64_MAX - 489;
        wrapped.observe({beforeWrap, 0, true, true}, beforeWrap);
        wrapped.observe({510, 100, true, true}, 510);
        wrapped.update(510);
        if (std::fabs(wrapped.filteredLux() - roseTo) > 0.001f)
            return false;

        AutomaticBrightness hysteresis;
        config.filter = {1, 1};
        config.hysteresis = {10, 0};
        hysteresis.configure(config, 3000);
        hysteresis.observe({0, 500, true, true}, 0);
        hysteresis.update(0);
        const auto initial = hysteresis.target();
        hysteresis.observe({100, 525, true, true}, 100);
        hysteresis.update(100);
        if (hysteresis.target() != initial || hysteresis.candidate() <= initial)
            return false;
        hysteresis.observe({200, 560, true, true}, 200);
        hysteresis.update(200);
        if (hysteresis.target() <= initial)
            return false;
        hysteresis.observe({300, 970, true, true}, 300);
        hysteresis.update(300);
        if (hysteresis.target() == 255)
            return false;
        hysteresis.observe({400, 1000, true, true}, 400);
        hysteresis.update(400);
        if (hysteresis.target() != 255)
            return false;

        config.maxBrightnessPercent = 60;
        hysteresis.configure(config, 3000);
        hysteresis.update(400);
        if (hysteresis.filteredLux() != 1000 || hysteresis.target() != 153)
            return false;
        hysteresis.observe({500, 0, true, true}, 500);
        hysteresis.update(500);
        if (hysteresis.target() != 3)
            return false;

        BrightnessController transition(64);
        transition.setTarget(153, 10, 500);
        transition.update(260);
        if (transition.getTarget() != 153 || transition.getCurrent() != 108)
            return false;
        transition.update(510);
        return transition.getCurrent() == 153;
    }
}
