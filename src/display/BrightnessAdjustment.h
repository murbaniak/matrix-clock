#pragma once

#include <algorithm>
#include <cstdint>
#include "../config/BrightnessConfig.h"

namespace BrightnessAdjustment
{
    constexpr uint8_t manualLevel(uint8_t percent)
    {
        return static_cast<uint8_t>((percent * 255 + 50) / 100);
    }

    constexpr uint8_t manualPercent(uint8_t level)
    {
        const int percent = (level * 100 + 127) / 255;
        return static_cast<uint8_t>(percent < 5 ? 5 : percent);
    }

    inline uint8_t correctedLevel(uint8_t calculated, uint8_t percent)
    {
        return static_cast<uint8_t>(std::min(255, (calculated * percent + 50) / 100));
    }

    constexpr uint8_t adjust(BrightnessMode mode, uint8_t value, bool increase)
    {
        if (mode == BrightnessMode::Manual)
            return static_cast<uint8_t>(std::clamp(value + (increase ? 5 : -5), 5, 100));

        using namespace AutomaticCorrection;
        const int slot = increase ? value / Step + 1 : (static_cast<int>(value) - 1) / Step;
        return static_cast<uint8_t>(std::clamp(slot * Step, Minimum, Maximum));
    }
}
