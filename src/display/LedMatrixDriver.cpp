
#include "LedMatrixDriver.h"

#include <algorithm>
#include "DiagnosticsConfig.h"

LedMatrixDriver::LedMatrixDriver()
    : _strip(
          BoardConfig::PIXEL_COUNT,
          BoardConfig::LED_DATA
      ),
      _brightness(
          BoardConfig::LED_DEFAULT_BRIGHTNESS
      ),
      _powerLimiter(),
      _powerStatus()
{
}

void LedMatrixDriver::begin()
{
    _strip.Begin();

#if defined(WOKWI_SIMULATION) && DIAGNOSTICS_LEVEL == 0
    // Temporary checkpoints for the intermittent pre-POST software restart stall.
    Serial.println("[STARTUP] LED initialization complete; initial LED transmission begin");
    Serial.flush();
#endif
    clear();
#if defined(WOKWI_SIMULATION) && DIAGNOSTICS_LEVEL == 0
    Serial.println("[STARTUP] Initial LED transmission returned");
    Serial.flush();
#endif
}

// --------------------------------------------------
// Brightness
// --------------------------------------------------

void LedMatrixDriver::setBrightness(
    uint8_t brightness
)
{
    _brightness = brightness;
}

uint8_t LedMatrixDriver::getBrightness() const
{
    return _brightness;
}

uint8_t LedMatrixDriver::getEffectiveBrightness() const
{
    return _powerStatus.effectiveBrightness;
}

const PowerStatus& LedMatrixDriver::getPowerStatus() const
{
    return _powerStatus;
}

// --------------------------------------------------
// Physical pixel mapping
// --------------------------------------------------

uint16_t LedMatrixDriver::physicalIndex(
    uint8_t x,
    uint8_t y
) const
{
    const uint16_t rowOffset =
        y * BoardConfig::MATRIX_WIDTH;

    if ((y % 2) == 0)
    {
        return rowOffset + x;
    }

    return rowOffset +
        BoardConfig::MATRIX_WIDTH - 1 - x;
}

// --------------------------------------------------
// Hardware colour conversion
// --------------------------------------------------

LedMatrixDriver::PixelColor
LedMatrixDriver::convertColor(
    const MatrixColor& color
) const
{
#ifdef WOKWI_SIMULATION

    // Simulate the dedicated white channel
    // using the RGB-only Wokwi matrix.

    return RgbColor(
        static_cast<uint8_t>(
            std::min<int>(255, color.r + color.w)
        ),
        static_cast<uint8_t>(
            std::min<int>(255, color.g + color.w)
        ),
        static_cast<uint8_t>(
            std::min<int>(255, color.b + color.w)
        )
    );

#else

    return RgbwColor(
        color.r,
        color.g,
        color.b,
        color.w
    );

#endif
}

// --------------------------------------------------
// Frame transmission
// --------------------------------------------------

void LedMatrixDriver::show(
    const FrameBuffer& frameBuffer
)
{
    // Determine the maximum permissible brightness
    // for this particular framebuffer.

    _powerStatus = _powerLimiter.evaluate(
        frameBuffer,
        _brightness
    );

    const uint8_t effectiveBrightness =
        _powerStatus.effectiveBrightness;

    for (uint8_t y = 0;
         y < BoardConfig::MATRIX_HEIGHT;
         y++)
    {
        for (uint8_t x = 0;
             x < BoardConfig::MATRIX_WIDTH;
             x++)
        {
            const MatrixColor color =
                frameBuffer.getPixel(x, y);

            const MatrixColor scaled =
                color.scaled(effectiveBrightness);

            _strip.SetPixelColor(
                physicalIndex(x, y),
                convertColor(scaled)
            );
        }
    }

    _strip.Show();
}

// --------------------------------------------------
// Clear physical display
// --------------------------------------------------

void LedMatrixDriver::clear()
{
    _strip.ClearTo(
        convertColor(MatrixColors::Black)
    );

    _strip.Show();

    const PowerConfig& config =
        _powerLimiter.getConfig();

    const uint32_t idleCurrentMa =
        static_cast<uint32_t>(
            BoardConfig::PIXEL_COUNT
        ) * config.idleCurrentMa;

    _powerStatus = PowerStatus{};

    _powerStatus.requestedBrightness =
        _brightness;

    _powerStatus.effectiveBrightness =
        _brightness;

    _powerStatus.requestedCurrentMa =
        idleCurrentMa;

    _powerStatus.effectiveCurrentMa =
        idleCurrentMa;

    if (idleCurrentMa > config.currentLimitMa)
    {
        _powerStatus.effectiveBrightness = 0;
        _powerStatus.limitingActive = true;
        _powerStatus.limitAchievable = false;
    }
}
