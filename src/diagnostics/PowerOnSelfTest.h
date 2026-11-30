
#pragma once

#include <cstdint>

#include "../graphics/FrameBuffer.h"
#include "../graphics/Graphics.h"
#include "../display/LedMatrixDriver.h"

struct PostConfig
{
    bool enabled = true;

#ifdef WOKWI_SIMULATION
    uint8_t brightness = 255;
#else
    uint8_t brightness = 64;
#endif

    uint16_t MatrixColorDurationMs  = 500;
    uint16_t cornerDurationMs = 500;
    uint16_t sweepStepMs      = 30;

    bool testMatrixColors  = true;
    bool testCorners = true;
    bool testSweep   = true;
};

class PowerOnSelfTest
{
public:
    PowerOnSelfTest(
        FrameBuffer& frameBuffer,
        Graphics& graphics,
        LedMatrixDriver& driver,
        const PostConfig& config = PostConfig{}
    );

    void run();

private:
    FrameBuffer& _frameBuffer;
    Graphics& _graphics;
    LedMatrixDriver& _driver;

    PostConfig _config;

    void show();

    void testMatrixColorChannels();
    void testCornerPixels();
    void testColumnSweep();
};
