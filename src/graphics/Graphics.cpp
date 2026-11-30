
#include "Graphics.h"

#include <algorithm>
#include <cstdlib>

Graphics::Graphics(FrameBuffer& frameBuffer)
    : _frameBuffer(frameBuffer)
{
}

void Graphics::clear(const MatrixColor& MatrixColor)
{
    _frameBuffer.clear(MatrixColor);
}

void Graphics::drawPixel(
    int16_t x,
    int16_t y,
    const MatrixColor& MatrixColor
)
{
    _frameBuffer.setPixel(x, y, MatrixColor);
}

void Graphics::drawHorizontalLine(
    int16_t x,
    int16_t y,
    int16_t width,
    const MatrixColor& MatrixColor
)
{
    if (width <= 0 ||
        y < 0 ||
        y >= FrameBuffer::Height)
    {
        return;
    }

    const int32_t start =
        std::max<int32_t>(0, x);

    const int32_t end =
        std::min<int32_t>(
            FrameBuffer::Width,
            static_cast<int32_t>(x) + width
        );

    for (int32_t px = start; px < end; px++)
    {
        drawPixel(px, y, MatrixColor);
    }
}

void Graphics::drawVerticalLine(
    int16_t x,
    int16_t y,
    int16_t height,
    const MatrixColor& MatrixColor
)
{
    if (height <= 0 ||
        x < 0 ||
        x >= FrameBuffer::Width)
    {
        return;
    }

    const int32_t start =
        std::max<int32_t>(0, y);

    const int32_t end =
        std::min<int32_t>(
            FrameBuffer::Height,
            static_cast<int32_t>(y) + height
        );

    for (int32_t py = start; py < end; py++)
    {
        drawPixel(x, py, MatrixColor);
    }
}

void Graphics::drawLine(
    int16_t x0,
    int16_t y0,
    int16_t x1,
    int16_t y1,
    const MatrixColor& MatrixColor
)
{
    // Bresenham's line algorithm.
    int32_t x = x0;
    int32_t y = y0;

    const int32_t dx =
        std::abs(static_cast<int32_t>(x1) - x0);

    const int32_t dy =
        -std::abs(static_cast<int32_t>(y1) - y0);

    const int32_t sx = x0 < x1 ? 1 : -1;
    const int32_t sy = y0 < y1 ? 1 : -1;

    int32_t error = dx + dy;

    while (true)
    {
        drawPixel(x, y, MatrixColor);

        if (x == x1 && y == y1)
        {
            break;
        }

        const int32_t e2 = 2 * error;

        if (e2 >= dy)
        {
            error += dy;
            x += sx;
        }

        if (e2 <= dx)
        {
            error += dx;
            y += sy;
        }
    }
}

void Graphics::drawRect(
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    const MatrixColor& MatrixColor
)
{
    if (width <= 0 || height <= 0)
    {
        return;
    }

    const int32_t right =
        static_cast<int32_t>(x) + width - 1;

    const int32_t bottom =
        static_cast<int32_t>(y) + height - 1;

    drawHorizontalLine(x, y, width, MatrixColor);
    drawVerticalLine(x, y, height, MatrixColor);

    if (bottom >= 0 && bottom < FrameBuffer::Height)
    {
        drawHorizontalLine(x, bottom, width, MatrixColor);
    }

    if (right >= 0 && right < FrameBuffer::Width)
    {
        drawVerticalLine(right, y, height, MatrixColor);
    }
}

void Graphics::fillRect(
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    const MatrixColor& MatrixColor
)
{
    if (width <= 0 || height <= 0)
    {
        return;
    }

    const int32_t startY =
        std::max<int32_t>(0, y);

    const int32_t endY =
        std::min<int32_t>(
            FrameBuffer::Height,
            static_cast<int32_t>(y) + height
        );

    for (int32_t py = startY; py < endY; py++)
    {
        drawHorizontalLine(
            x,
            py,
            width,
            MatrixColor
        );
    }
}
