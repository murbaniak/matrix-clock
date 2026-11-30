
#pragma once

#include <cstdint>

#include "BoardConfig.h"
#include "MatrixColor.h"

class FrameBuffer
{
public:
    static constexpr int16_t Width =
        BoardConfig::MATRIX_WIDTH;

    static constexpr int16_t Height =
        BoardConfig::MATRIX_HEIGHT;

    static constexpr uint16_t PixelCount =
        BoardConfig::PIXEL_COUNT;

    FrameBuffer();

    void clear(
        const MatrixColor& MatrixColor = MatrixColors::Black
    );

    void setPixel(
        int16_t x,
        int16_t y,
        const MatrixColor& MatrixColor
    );

    MatrixColor getPixel(
        int16_t x,
        int16_t y
    ) const;

    bool isInside(
        int16_t x,
        int16_t y
    ) const;

    const MatrixColor* data() const;

private:
    MatrixColor _pixels[PixelCount];

    uint16_t pixelIndex(
        int16_t x,
        int16_t y
    ) const;
};
