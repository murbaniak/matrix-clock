
#include <Arduino.h>

#include "PowerOnSelfTest.h"

PowerOnSelfTest::PowerOnSelfTest(
    FrameBuffer& frameBuffer,
    Graphics& graphics,
    LedMatrixDriver& driver,
    const PostConfig& config
)
    : _frameBuffer(frameBuffer),
      _graphics(graphics),
      _driver(driver),
      _config(config)
{
}

void PowerOnSelfTest::show()
{
    _driver.show(_frameBuffer);
}

void PowerOnSelfTest::testMatrixColorChannels()
{
    Serial.println("[POST] Testing RED");

    _graphics.clear(MatrixColors::Red);
    show();
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing GREEN");

    _graphics.clear(MatrixColors::Green);
    show();
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing BLUE");

    _graphics.clear(MatrixColors::Blue);
    show();
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing WHITE");

    _graphics.clear(MatrixColors::White);
    show();
    delay(_config.MatrixColorDurationMs);
}

void PowerOnSelfTest::testCornerPixels()
{
    Serial.println("[POST] Testing matrix corners");

    _graphics.clear();

    _graphics.drawPixel(
        0,
        0,
        MatrixColors::Red
    );

    _graphics.drawPixel(
        FrameBuffer::Width - 1,
        0,
        MatrixColors::Green
    );

    _graphics.drawPixel(
        0,
        FrameBuffer::Height - 1,
        MatrixColors::Blue
    );

    _graphics.drawPixel(
        FrameBuffer::Width - 1,
        FrameBuffer::Height - 1,
        MatrixColors::White
    );

    show();

    delay(_config.cornerDurationMs);
}

void PowerOnSelfTest::testColumnSweep()
{
    Serial.println("[POST] Testing column mapping");

    for (int16_t x = 0;
         x < FrameBuffer::Width;
         x++)
    {
        _graphics.clear();

        _graphics.drawVerticalLine(
            x,
            0,
            FrameBuffer::Height,
            MatrixColors::White
        );

        show();

        delay(_config.sweepStepMs);
    }
}

void PowerOnSelfTest::run()
{
    if (!_config.enabled)
    {
        Serial.println("[POST] Disabled");
        return;
    }

    const uint32_t startedAt = millis();

    // Preserve normal application brightness.
    const uint8_t previousBrightness =
        _driver.getBrightness();

    _driver.setBrightness(_config.brightness);

    Serial.println();
    Serial.println("============================");
    Serial.println(" MATRIX CLOCK POWER-ON TEST ");
    Serial.println("============================");

    Serial.printf(
        "[POST] Matrix: %u x %u\r\n",
        static_cast<unsigned>(FrameBuffer::Width),
        static_cast<unsigned>(FrameBuffer::Height)
    );

    Serial.printf(
        "[POST] Pixels: %u\r\n",
        static_cast<unsigned>(FrameBuffer::PixelCount)
    );

    Serial.printf(
        "[POST] Brightness: %u/255\r\n",
        static_cast<unsigned>(_config.brightness)
    );

    if (_config.testMatrixColors)
    {
        testMatrixColorChannels();
    }

    if (_config.testCorners)
    {
        testCornerPixels();
    }

    if (_config.testSweep)
    {
        testColumnSweep();
    }

    _graphics.clear();
    show();

    // Restore normal application brightness.
    _driver.setBrightness(previousBrightness);

    Serial.printf(
        "[POST] Sequence completed in %lu ms\r\n",
        static_cast<unsigned long>(
            millis() - startedAt
        )
    );

    Serial.println("[POST] Visual inspection required");
    Serial.println("============================");
    Serial.println();
}
