#include "DiagnosticsConfig.h"

#if DIAGNOSTICS_LEVEL >= 1


#include "PowerLimiterTest.h"

#include <Arduino.h>

#include "../display/PowerLimiter.h"
#include "../graphics/FrameBuffer.h"
#include "../graphics/MatrixColor.h"

namespace
{
    struct TestCase
    {
        const char* name;
        MatrixColor color;
    };

    const TestCase TestCases[] =
    {
        { "Black", MatrixColors::Black },
        { "Red", MatrixColors::Red },
        { "Green", MatrixColors::Green },
        { "Blue", MatrixColors::Blue },
        { "White", MatrixColors::White },
        { "Yellow", MatrixColors::Yellow },
        { "RGB White", MatrixColors::RGBWhite },
        { "RGBW", MatrixColor(255, 255, 255, 255) }
    };
}

bool PowerLimiterTest::run()
{
    Serial.println();
    FrameBuffer frameBuffer;
    PowerLimiter limiter;

    const uint32_t currentLimit =
        limiter.getConfig().currentLimitMa;

    bool allPassed = true;

    for (const TestCase& test : TestCases)
    {
        frameBuffer.clear(test.color);

        const PowerStatus status =
            limiter.evaluate(frameBuffer, 255);

        const uint32_t actualCurrent =
            limiter.estimateCurrentMa(
                frameBuffer,
                status.effectiveBrightness
            );

        bool passed =
            status.limitAchievable &&
            actualCurrent <= currentLimit &&
            actualCurrent == status.effectiveCurrentMa;

        // Verify that the highest possible
        // permissible brightness was selected.
        if (status.effectiveBrightness < 255)
        {
            const uint32_t nextCurrent =
                limiter.estimateCurrentMa(
                    frameBuffer,
                    status.effectiveBrightness + 1
                );

            passed =
                passed &&
                nextCurrent > currentLimit;
        }

        // Verify that the original framebuffer
        // has not been modified.
        for (uint16_t i = 0;
             i < FrameBuffer::PixelCount;
             i++)
        {
            if (frameBuffer.data()[i] != test.color)
            {
                passed = false;
                break;
            }
        }

        if (!passed)
        {
            Serial.printf(
                "[POWER TEST] %-10s "
                "requested: %5lu mA, "
                "effective: %5lu mA, "
                "brightness: %3u, "
                "%s\r\n",

                test.name,

                static_cast<unsigned long>(
                    status.requestedCurrentMa
                ),

                static_cast<unsigned long>(
                    status.effectiveCurrentMa
                ),

                static_cast<unsigned>(
                    status.effectiveBrightness
                ),

                passed ? "PASS" : "FAIL"
            );
        }

        allPassed = allPassed && passed;
    }

    // Verify zero brightness.
    frameBuffer.clear(
        MatrixColor(255, 255, 255, 255)
    );

    const PowerStatus zero =
        limiter.evaluate(frameBuffer, 0);

    const uint32_t expectedIdle =
        FrameBuffer::PixelCount *
        limiter.getConfig().idleCurrentMa;

    const bool zeroPassed =
        zero.effectiveBrightness == 0 &&
        zero.effectiveCurrentMa == expectedIdle;

    if (!zeroPassed)
    {
        Serial.printf(
            "[POWER TEST] Zero brightness: %s\r\n",
            zeroPassed ? "PASS" : "FAIL"
        );
    }

    allPassed = allPassed && zeroPassed;

    // Verify an impossible current limit.
    PowerConfig invalidConfig;

    invalidConfig.currentLimitMa = 0;

    PowerLimiter invalidLimiter(invalidConfig);

    const PowerStatus invalid =
        invalidLimiter.evaluate(frameBuffer, 255);

    const bool invalidPassed =
        !invalid.limitAchievable &&
        invalid.limitingActive &&
        invalid.effectiveBrightness == 0 &&
        invalid.effectiveCurrentMa == expectedIdle;

    if (!invalidPassed)
    {
        Serial.printf(
            "[POWER TEST] Impossible limit: %s\r\n",
            invalidPassed ? "PASS" : "FAIL"
        );
    }

    allPassed = allPassed && invalidPassed;

    return allPassed;
}

#endif
