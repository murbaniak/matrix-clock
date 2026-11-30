
#pragma once

#include <cstdint>

struct Glyph
{
    uint8_t width;
    const uint8_t* rows;
};

class Font
{
public:
    virtual ~Font() = default;

    virtual uint8_t height() const = 0;

    virtual uint8_t spacing() const = 0;

    virtual Glyph getGlyph(
        uint32_t codepoint
    ) const = 0;
};
