
#pragma once

#include <Arduino.h>
#include <NeoPixelBus.h>

#include "BoardConfig.h"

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

struct PostConfig
{
    bool enabled = true;

#ifdef WOKWI_SIMULATION
    uint8_t brightness = 255;
#else
    uint8_t brightness = 64;
#endif

    uint16_t colorDurationMs  = 500;
    uint16_t cornerDurationMs = 500;
    uint16_t sweepStepMs      = 30;

    bool testColors  = true;
    bool testCorners = true;
    bool testSweep   = true;
};

class PowerOnSelfTest
{
public:
    explicit PowerOnSelfTest(
        LedStrip& strip,
        const PostConfig& config = PostConfig{}
    );

    void run();

private:
    LedStrip& _strip;
    PostConfig _config;

    PixelColor makeColor(
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t w = 0
    ) const;

    uint16_t pixelIndex(
        uint8_t x,
        uint8_t y
    ) const;

    void setPixel(
        uint8_t x,
        uint8_t y,
        PixelColor color
    );

    void clear();
    void fill(PixelColor color);

    void testColorChannels();
    void testCornerPixels();
    void testColumnSweep();
};
