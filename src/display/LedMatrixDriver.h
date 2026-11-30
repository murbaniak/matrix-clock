
#pragma once

#include <Arduino.h>
#include <NeoPixelBus.h>

#include "BoardConfig.h"
#include "../graphics/FrameBuffer.h"
#include "../graphics/MatrixColor.h"

class LedMatrixDriver
{
public:
    LedMatrixDriver();

    void begin();

    void show(const FrameBuffer& frameBuffer);

    void clear();

    void setBrightness(uint8_t brightness);

    uint8_t getBrightness() const;

private:

#ifdef WOKWI_SIMULATION

    using PixelFeature = NeoGrbFeature;
    using PixelColor   = RgbColor;

#else

    using PixelFeature = NeoGrbwFeature;
    using PixelColor   = RgbwColor;

#endif

    using LedStrip = NeoPixelBus<
        PixelFeature,
        NeoEsp32Rmt0800KbpsMethod
    >;

    LedStrip _strip;

    uint8_t _brightness;

    uint16_t physicalIndex(
        uint8_t x,
        uint8_t y
    ) const;

    PixelColor convertColor(
        const MatrixColor& color
    ) const;
};
