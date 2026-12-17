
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


// --------------------------------------------------
// Font management
// --------------------------------------------------

void Graphics::setFont(const Font& font)
{
    _font = &font;
}

const Font* Graphics::getFont() const
{
    return _font;
}

uint8_t Graphics::getFontHeight() const
{
    return _font ? _font->height() : 0;
}

// --------------------------------------------------
// UTF-8 decoding
// --------------------------------------------------

uint32_t Graphics::decodeUtf8(
    const char*& text
)
{
    const uint8_t first =
        static_cast<uint8_t>(*text++);

    // Single-byte ASCII
    if (first < 0x80)
    {
        return first;
    }

    uint8_t continuationCount;
    uint32_t codepoint;
    uint32_t minimum;

    if ((first & 0xE0) == 0xC0)
    {
        continuationCount = 1;
        codepoint = first & 0x1F;
        minimum = 0x80;
    }
    else if ((first & 0xF0) == 0xE0)
    {
        continuationCount = 2;
        codepoint = first & 0x0F;
        minimum = 0x800;
    }
    else if ((first & 0xF8) == 0xF0)
    {
        continuationCount = 3;
        codepoint = first & 0x07;
        minimum = 0x10000;
    }
    else
    {
        return '?';
    }

    for (uint8_t i = 0;
         i < continuationCount;
         i++)
    {
        const uint8_t next =
            static_cast<uint8_t>(*text);

        if ((next & 0xC0) != 0x80)
        {
            return '?';
        }

        codepoint =
            (codepoint << 6) | (next & 0x3F);

        text++;
    }

    // Reject invalid Unicode values.
    if (codepoint < minimum ||
        codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 &&
         codepoint <= 0xDFFF))
    {
        return '?';
    }

    return codepoint;
}

// --------------------------------------------------
// Text measurement
// --------------------------------------------------

int32_t Graphics::measureText(
    const char* text
) const
{
    const ContentRun run{text, MatrixColors::Black};
    return measureContent(&run, 1);
}

int32_t Graphics::layoutContent(const ContentRun* runs, size_t count, uint64_t* key,
                                int32_t x, int16_t y,
                                int16_t left, int16_t right) const
{
    if (!_font)
        return 0;

    int32_t width = 0;
    bool first = true;
    for (size_t i = 0; i < count; ++i)
    {
        const auto& run = runs[i];
        const char* text = run.text;
        // Inline icons share a non-Unicode layout key. Changing their pixels
        // never alters the width or resets the scroller.
        constexpr uint32_t InlineIcon = 0x110000;
        uint32_t symbol = run.icon5x7 ? InlineIcon : run.symbol;
        while (symbol || (text && *text))
        {
            const uint32_t codepoint = symbol ? symbol : decodeUtf8(text);
            symbol = 0;
            const auto* icon = codepoint == InlineIcon ? run.icon5x7 : nullptr;
            const Glyph glyph = icon ? Glyph{5, icon} : _font->getGlyph(codepoint);
            if (!first)
                width += _font->spacing();
            first = false;
            if (key)
                *key = (*key ^ codepoint) * 1099511628211ULL;
            if (left < right && run.visible && x + width < right && x + width + glyph.width > left)
                drawClippedChar(x + width, y, codepoint, run.color, nullptr, left, right, icon);
            width += glyph.width;
        }
    }
    return width;
}

int32_t Graphics::measureContent(const ContentRun* runs, size_t count) const
{
    return layoutContent(runs, count, nullptr);
}

void Graphics::drawContent(int16_t left, int16_t width, int16_t y, const ContentRun* runs,
                           size_t count, HorizontalScroller& scroller,
                           const ContentPresentationConfig& config, uint64_t nowMs)
{
    if (width <= 0)
        return;

    const int16_t clipLeft = std::max<int16_t>(0, left);
    const int16_t clipRight = std::min<int32_t>(FrameBuffer::Width, static_cast<int32_t>(left) + width);
    uint64_t key = 14695981039346656037ULL ^ reinterpret_cast<uintptr_t>(_font);
    const int32_t contentWidth = layoutContent(runs, count, &key);
    const bool viewportVisible = clipLeft < clipRight;
    const auto position = scroller.position(contentWidth, width, key, config, nowMs, viewportVisible);
    if (!viewportVisible || contentWidth <= 0)
        return;

    const int32_t x = static_cast<int32_t>(left) + position.x;
    layoutContent(runs, count, nullptr, x, y, clipLeft, clipRight);
    if (position.repeatDistance && x + position.repeatDistance < clipRight)
        layoutContent(runs, count, nullptr, x + position.repeatDistance, y, clipLeft, clipRight);
}

// --------------------------------------------------
// Character rendering
// --------------------------------------------------

int16_t Graphics::drawChar(
    int16_t x,
    int16_t y,
    uint32_t codepoint,
    const MatrixColor& color,
    const MatrixColor* background
)
{
    return drawClippedChar(x, y, codepoint, color, background, 0, FrameBuffer::Width);
}

int16_t Graphics::drawClippedChar(
    int32_t x, int16_t y, uint32_t codepoint, const MatrixColor& color,
    const MatrixColor* background, int16_t left, int16_t right, const uint8_t* icon5x7) const
{
    if (!_font)
    {
        return 0;
    }

    const Glyph glyph = icon5x7 ? Glyph{5, icon5x7} : _font->getGlyph(codepoint);

    for (uint8_t row = 0;
         row < (icon5x7 ? 7 : _font->height());
         row++)
    {
        const int32_t py =
            static_cast<int32_t>(y) + row;

        if (py < 0 || py >= FrameBuffer::Height)
        {
            continue;
        }

        const uint8_t bits = glyph.rows[row];

        for (uint8_t col = 0;
             col < glyph.width;
             col++)
        {
            const int32_t px =
                static_cast<int32_t>(x) + col;

            if (px < left || px >= right)
            {
                continue;
            }

            const uint8_t mask =
                1U << (glyph.width - 1 - col);

            if (bits & mask)
            {
                _frameBuffer.setPixel(px, py, color);
            }
            else if (background)
            {
                _frameBuffer.setPixel(px, py, *background);
            }
        }
    }

    return glyph.width;
}

// --------------------------------------------------
// Text rendering
// --------------------------------------------------

void Graphics::drawText(
    int16_t x,
    int16_t y,
    const char* text,
    const MatrixColor& color,
    const MatrixColor* background
)
{
    if (!_font || !text)
    {
        return;
    }

    int32_t cursorX = x;

    while (*text)
    {
        const uint32_t codepoint =
            decodeUtf8(text);

        const Glyph glyph =
            _font->getGlyph(codepoint);

        // Remaining characters are off-screen.
        if (cursorX >= FrameBuffer::Width)
        {
            break;
        }

        // Skip characters completely left of screen.
        if (cursorX + glyph.width > 0)
        {
            drawChar(
                static_cast<int16_t>(cursorX),
                y,
                codepoint,
                color,
                background
            );
        }

        cursorX += glyph.width;

        // Add spacing only between characters.
        if (*text)
        {
            if (background)
            {
                for (uint8_t s = 0;
                     s < _font->spacing();
                     s++)
                {
                    const int32_t px = cursorX + s;

                    if (px >= 0 &&
                        px < FrameBuffer::Width)
                    {
                        drawVerticalLine(
                            px,
                            y,
                            _font->height(),
                            *background
                        );
                    }
                }
            }

            cursorX += _font->spacing();
        }
    }
}

// --------------------------------------------------
// Centered text
// --------------------------------------------------

void Graphics::drawTextCentered(
    int16_t y,
    const char* text,
    const MatrixColor& color,
    const MatrixColor* background
)
{
    const int32_t width = measureText(text);

    const int32_t x =
        (FrameBuffer::Width - width) / 2;

    // Avoid narrowing an extreme negative position.
    if (x < -32768)
    {
        return;
    }

    drawText(
        static_cast<int16_t>(x),
        y,
        text,
        color,
        background
    );
}

// --------------------------------------------------
// Right-aligned text
// --------------------------------------------------

void Graphics::drawTextRight(
    int16_t y,
    const char* text,
    const MatrixColor& color,
    const MatrixColor* background
)
{
    const int32_t width = measureText(text);

    const int32_t x =
        FrameBuffer::Width - width;

    if (x < -32768)
    {
        return;
    }

    drawText(
        static_cast<int16_t>(x),
        y,
        text,
        color,
        background
    );
}
