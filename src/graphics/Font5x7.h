
#pragma once

#include "Font.h"

class Font5x7 : public Font
{
public:
    uint8_t height() const override;

    uint8_t spacing() const override;

    Glyph getGlyph(
        uint32_t codepoint
    ) const override;
};
