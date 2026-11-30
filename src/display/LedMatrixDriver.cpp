
#include "LedMatrixDriver.h"

LedMatrixDriver::LedMatrixDriver()
    : _strip(
          BoardConfig::PIXEL_COUNT,
          BoardConfig::LED_DATA
      ),
      _brightness(255)
{
}

void LedMatrixDriver::begin()
{
    _strip.Begin();
    clear();
}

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

uint16_t LedMatrixDriver::physicalIndex(
    uint8_t x,
    uint8_t y
) const
{
    const uint16_t rowOffset =
        y * BoardConfig::MATRIX_WIDTH;

    if (y % 2 == 0)
    {
        return rowOffset + x;
    }

    return rowOffset +
        (BoardConfig::MATRIX_WIDTH - 1 - x);
}

LedMatrixDriver::PixelColor
LedMatrixDriver::convertColor(
    const MatrixColor& color
) const
{
#ifdef WOKWI_SIMULATION

    return RgbColor(
        min(255, color.r + color.w),
        min(255, color.g + color.w),
        min(255, color.b + color.w)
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

void LedMatrixDriver::show(
    const FrameBuffer& frameBuffer
)
{
    for (uint8_t y = 0;
         y < BoardConfig::MATRIX_HEIGHT;
         y++)
    {
        for (uint8_t x = 0;
             x < BoardConfig::MATRIX_WIDTH;
             x++)
        {
            const MatrixColor color =
                frameBuffer.getPixel(x, y)
                    .scaled(_brightness);

            _strip.SetPixelColor(
                physicalIndex(x, y),
                convertColor(color)
            );
        }
    }

    _strip.Show();
}

void LedMatrixDriver::clear()
{
    _strip.ClearTo(convertColor(MatrixColors::Black));
    _strip.Show();
}
