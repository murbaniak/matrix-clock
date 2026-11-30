#pragma once

#include <cstdint>

#include "FrameBuffer.h"
#include "MatrixColor.h"
#include "Font.h"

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


    // --------------------------------------------------
    // Font management
    // --------------------------------------------------

    void setFont(const Font& font);

    const Font* getFont() const;

    uint8_t getFontHeight() const;

    // --------------------------------------------------
    // Text measurement
    // --------------------------------------------------

    int32_t measureText(const char* text) const;

    // --------------------------------------------------
    // Character rendering
    // --------------------------------------------------

    int16_t drawChar(
        int16_t x,
        int16_t y,
        uint32_t codepoint,
        const MatrixColor& color,
        const MatrixColor* background = nullptr
    );

    // --------------------------------------------------
    // Text rendering
    // --------------------------------------------------

    void drawText(
        int16_t x,
        int16_t y,
        const char* text,
        const MatrixColor& color,
        const MatrixColor* background = nullptr
    );

    void drawTextCentered(
        int16_t y,
        const char* text,
        const MatrixColor& color,
        const MatrixColor* background = nullptr
    );

    void drawTextRight(
        int16_t y,
        const char* text,
        const MatrixColor& color,
        const MatrixColor* background = nullptr
    );


private:
    FrameBuffer& _frameBuffer;

    const Font* _font = nullptr;

    static uint32_t decodeUtf8(
        const char*& text
    );

};
