#pragma once

#include <array>
#include <cmath>
#include "../graphics/MatrixColor.h"

struct TemperatureForeground
{
    static constexpr int Minimum = -1000;
    static constexpr int Maximum = 1500;
    static constexpr size_t Count = 5;
    struct Anchor
    {
        int16_t tenthsC;
        MatrixColor color;
        bool operator==(const Anchor& other) const
        {
            return tenthsC == other.tenthsC && color == other.color;
        }
    };

    bool temperatureDependent = false;
    std::array<Anchor, Count> anchors{{
        {100, MatrixColors::Blue}, {160, MatrixColors::Cyan}, {210, MatrixColors::Green},
        {250, MatrixColors::Yellow}, {300, MatrixColors::Red}
    }};

    static TemperatureForeground outdoor()
    {
        TemperatureForeground config;
        constexpr int16_t thresholds[] = {-100, 50, 220, 280, 350};
        for (size_t i = 0; i < Count; ++i)
            config.anchors[i].tenthsC = thresholds[i];
        return config;
    }

    bool valid() const
    {
        if (anchors.front().tenthsC < Minimum || anchors.back().tenthsC > Maximum)
            return false;
        for (size_t i = 1; i < Count; ++i)
            if (anchors[i - 1].tenthsC >= anchors[i].tenthsC)
                return false;
        return true;
    }

    MatrixColor colorAt(float celsius) const
    {
        const float value = celsius * 10.0f;
        if (value <= anchors.front().tenthsC)
            return anchors.front().color;
        for (size_t i = 1; i < Count; ++i)
        {
            const auto& a = anchors[i - 1];
            const auto& b = anchors[i];
            if (value > b.tenthsC)
                continue;
            const float weight = (value - a.tenthsC) / (b.tenthsC - a.tenthsC);
            const auto blend = [weight](uint8_t from, uint8_t to) {
                return static_cast<uint8_t>(std::round(from + (to - from) * weight));
            };
            return {blend(a.color.r, b.color.r), blend(a.color.g, b.color.g),
                    blend(a.color.b, b.color.b), blend(a.color.w, b.color.w)};
        }
        return anchors.back().color;
    }

    bool operator==(const TemperatureForeground& other) const
    {
        return temperatureDependent == other.temperatureDependent && anchors == other.anchors;
    }
};
