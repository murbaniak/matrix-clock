
#pragma once

#include <cstdint>

#include "BoardConfig.h"
#include "../graphics/FrameBuffer.h"

struct PowerConfig
{
    uint32_t currentLimitMa =
        BoardConfig::LED_CURRENT_LIMIT_MA;

    uint16_t redCurrentMa =
        BoardConfig::LED_RED_CURRENT_MA;

    uint16_t greenCurrentMa =
        BoardConfig::LED_GREEN_CURRENT_MA;

    uint16_t blueCurrentMa =
        BoardConfig::LED_BLUE_CURRENT_MA;

    uint16_t whiteCurrentMa =
        BoardConfig::LED_WHITE_CURRENT_MA;

    uint16_t idleCurrentMa =
        BoardConfig::LED_IDLE_CURRENT_MA;
};

struct PowerStatus
{
    uint8_t requestedBrightness = 0;
    uint8_t effectiveBrightness = 0;

    uint32_t requestedCurrentMa = 0;
    uint32_t effectiveCurrentMa = 0;

    bool limitingActive = false;
    bool limitAchievable = true;
};

class PowerLimiter
{
public:
    explicit PowerLimiter(
        const PowerConfig& config = PowerConfig{}
    );

    uint32_t estimateCurrentMa(
        const FrameBuffer& frameBuffer,
        uint8_t brightness
    ) const;

    PowerStatus evaluate(
        const FrameBuffer& frameBuffer,
        uint8_t brightness
    ) const;

    const PowerConfig& getConfig() const;

private:
    PowerConfig _config;
};
