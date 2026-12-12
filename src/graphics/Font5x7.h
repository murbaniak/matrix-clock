
#pragma once

#include "Font.h"

class Font5x7 : public Font
{
public:
    explicit constexpr Font5x7(bool preserveSetupCase = false) : _preserveSetupCase(preserveSetupCase) {}
    static constexpr uint8_t MaxGlyphWidth = 5;
    static constexpr uint8_t GlyphSpacing = 1;

    uint8_t height() const override;

    uint8_t spacing() const override;

    Glyph getGlyph(
        uint32_t codepoint
    ) const override;

private:
    bool _preserveSetupCase;
};
