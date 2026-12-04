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

    inline uint8_t adjust(BrightnessMode mode, uint8_t value, bool increase)
    {
        const bool manual = mode == BrightnessMode::Manual;
        const int step = manual ? 5 : 10;
        return static_cast<uint8_t>(std::clamp(value + (increase ? step : -step),
                                              manual ? 5 : 25, manual ? 100 : 200));
    }
}
