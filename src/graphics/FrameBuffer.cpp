#include "FrameBuffer.h"

FrameBuffer::FrameBuffer()
{
    clear();
}

bool FrameBuffer::isInside(
    int16_t x,
    int16_t y
) const
{
    return x >= 0 &&
           y >= 0 &&
           x < Width &&
           y < Height;
}

uint16_t FrameBuffer::pixelIndex(
    int16_t x,
    int16_t y
) const
{
    return static_cast<uint16_t>(
        y * Width + x
    );
}

void FrameBuffer::clear(const MatrixColor& MatrixColor)
{
    for (uint16_t i = 0; i < PixelCount; i++)
    {
        _pixels[i] = MatrixColor;
    }
}

void FrameBuffer::setPixel(
    int16_t x,
    int16_t y,
    const MatrixColor& MatrixColor
)
{
    if (!isInside(x, y))
    {
        return;
    }

    _pixels[pixelIndex(x, y)] = MatrixColor;
}

MatrixColor FrameBuffer::getPixel(
    int16_t x,
    int16_t y
) const
{
    if (!isInside(x, y))
    {
        return MatrixColors::Black;
    }

    return _pixels[pixelIndex(x, y)];
}

const MatrixColor* FrameBuffer::data() const
{
    return _pixels;
}
