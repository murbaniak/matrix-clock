#pragma once

#include <cstdint>

#include "FrameBuffer.h"
#include "MatrixColor.h"

class Graphics
{
public:
    explicit Graphics(FrameBuffer& frameBuffer);

    void clear(
        const MatrixColor& MatrixColor = MatrixColors::Black
    );

    void drawPixel(
        int16_t x,
        int16_t y,
        const MatrixColor& MatrixColor
    );

    void drawHorizontalLine(
        int16_t x,
        int16_t y,
        int16_t width,
        const MatrixColor& MatrixColor
    );

    void drawVerticalLine(
        int16_t x,
        int16_t y,
        int16_t height,
        const MatrixColor& MatrixColor
    );

    void drawLine(
        int16_t x0,
        int16_t y0,
        int16_t x1,
        int16_t y1,
        const MatrixColor& MatrixColor
    );

    void drawRect(
        int16_t x,
        int16_t y,
        int16_t width,
        int16_t height,
        const MatrixColor& MatrixColor
    );

    void fillRect(
        int16_t x,
        int16_t y,
        int16_t width,
        int16_t height,
        const MatrixColor& MatrixColor
    );

private:
    FrameBuffer& _frameBuffer;
};
