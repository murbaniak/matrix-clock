
#include <Arduino.h>
#include <esp_timer.h>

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

bool PowerOnSelfTest::waitForTransmission(int64_t deadlineUs) const
{
    while (esp_timer_get_time() < deadlineUs)
    {
        if (_driver.isTransmissionComplete())
            return esp_timer_get_time() < deadlineUs;
        vTaskDelay(1);
    }
    return false;
}

bool PowerOnSelfTest::sendFrame(const char* stage, bool clear)
{
    using Result = LedMatrixDriver::SubmissionResult;
    const int64_t deadlineUs = esp_timer_get_time() + TransmissionTimeoutUs;
    const char* reason = "transmitter did not become ready within 250 ms";
    while (waitForTransmission(deadlineUs))
    {
        const auto result = clear ? _driver.clear(true) : _driver.show(_frameBuffer, true);
        if (result == Result::Busy)
        {
            reason = "submission still busy at the 250 ms deadline";
            vTaskDelay(1);
            continue;
        }
        if (result == Result::Accepted)
        {
            if (waitForTransmission(deadlineUs))
                return true;
            reason = "transmission completion not confirmed within 250 ms";
        }
        else
        {
            reason = result == Result::Unchanged ? "required physical refresh was skipped"
                                                 : "transmission submission failed";
        }
        break;
    }
    Serial.printf("[POST] ERROR: %s: %s\r\n", stage, reason);
    return false;
}

bool PowerOnSelfTest::testMatrixColorChannels()
{
    Serial.println("[POST] Testing RED");

    _graphics.clear(MatrixColors::Red);
    if (!sendFrame("RED"))
        return false;
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing GREEN");

    _graphics.clear(MatrixColors::Green);
    if (!sendFrame("GREEN"))
        return false;
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing BLUE");

    _graphics.clear(MatrixColors::Blue);
    if (!sendFrame("BLUE"))
        return false;
    delay(_config.MatrixColorDurationMs);

    Serial.println("[POST] Testing WHITE");

    _graphics.clear(MatrixColors::White);
    if (!sendFrame("WHITE"))
        return false;
    delay(_config.MatrixColorDurationMs);
    return true;
}

bool PowerOnSelfTest::testCornerPixels()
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

    if (!sendFrame("matrix corners"))
        return false;
    delay(_config.cornerDurationMs);
    return true;
}

bool PowerOnSelfTest::testColumnSweep()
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

        if (!sendFrame("column mapping"))
            return false;
        delay(_config.sweepStepMs);
    }
    return true;
}

bool PowerOnSelfTest::run()
{
    if (!_config.enabled)
    {
        Serial.println("[POST] Disabled");
        return true;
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

    bool success = (!_config.testMatrixColors || testMatrixColorChannels()) &&
                   (!_config.testCorners || testCornerPixels()) &&
                   (!_config.testSweep || testColumnSweep());
    if (success)
    {
        _graphics.clear();
        success = sendFrame("final black frame", true);
    }

    // Restore normal application brightness.
    _driver.setBrightness(previousBrightness);
    if (!success)
        return false;

    Serial.printf(
        "[POST] Sequence completed in %lu ms\r\n",
        static_cast<unsigned long>(
            millis() - startedAt
        )
    );

    Serial.println("[POST] Visual inspection required");
    Serial.println("============================");
    Serial.println();
    return true;
}
