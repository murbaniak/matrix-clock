#include "Font5x7.h"
#include "FontSymbols.h"
#include <cstddef>

namespace
{
    // Lowercase letters in the fixed MatrixClock network name.
    constexpr char SetupLetters[] = "aciklortx";
    constexpr uint8_t SetupGlyphs[][7] = {
        {0,0,14,1,15,17,15}, {0,0,14,17,16,17,14}, {4,0,12,4,4,4,14},
        {16,16,18,20,24,20,18}, {12,4,4,4,4,4,14}, {0,0,14,17,17,17,14},
        {0,0,22,25,16,16,16}, {8,8,30,8,8,9,6}, {0,0,17,10,4,10,17}
    };
    static_assert(sizeof(SetupLetters) - 1 == sizeof(SetupGlyphs) / sizeof(SetupGlyphs[0]));
    // --------------------------------------------------
    // Numeric glyphs
    // --------------------------------------------------

    constexpr uint8_t Digits[10][7] =
    {
        // 0 - slashed zero
        {
            0b01110,
            0b10001,
            0b10011,
            0b10101,
            0b11001,
            0b10001,
            0b01110
        },

        // 1
        {
            0b00100,
            0b01100,
            0b00100,
            0b00100,
            0b00100,
            0b00100,
            0b01110
        },

        // 2
        {
            0b01110,
            0b10001,
            0b00001,
            0b00110,
            0b01000,
            0b10000,
            0b11111
        },

        // 3
        {
            0b01110,
            0b10001,
            0b00001,
            0b00110,
            0b00001,
            0b10001,
            0b01110
        },

        // 4
        {
            0b00010,
            0b00110,
            0b01010,
            0b10010,
            0b11111,
            0b00010,
            0b00010
        },

        // 5
        {
            0b11111,
            0b10000,
            0b10000,
            0b11110,
            0b00001,
            0b10001,
            0b01110
        },

        // 6
        {
            0b01110,
            0b10000,
            0b10000,
            0b11110,
            0b10001,
            0b10001,
            0b01110
        },

        // 7
        {
            0b11111,
            0b00001,
            0b00010,
            0b00100,
            0b01000,
            0b01000,
            0b01000
        },

        // 8
        {
            0b01110,
            0b10001,
            0b10001,
            0b01110,
            0b10001,
            0b10001,
            0b01110
        },

        // 9
        {
            0b01110,
            0b10001,
            0b10001,
            0b01111,
            0b00001,
            0b00001,
            0b01110
        }
    };

    // --------------------------------------------------
    // Uppercase letters
    // --------------------------------------------------

    constexpr uint8_t Letters[26][7] =
    {
        // A
        {
            0b01110, 0b10001, 0b10001, 0b11111,
            0b10001, 0b10001, 0b10001
        },

        // B
        {
            0b11110, 0b10001, 0b10001, 0b11110,
            0b10001, 0b10001, 0b11110
        },

        // C
        {
            0b01110, 0b10001, 0b10000, 0b10000,
            0b10000, 0b10001, 0b01110
        },

        // D
        {
            0b11110, 0b10001, 0b10001, 0b10001,
            0b10001, 0b10001, 0b11110
        },

        // E
        {
            0b11111, 0b10000, 0b10000, 0b11110,
            0b10000, 0b10000, 0b11111
        },

        // F
        {
            0b11111, 0b10000, 0b10000, 0b11110,
            0b10000, 0b10000, 0b10000
        },

        // G
        {
            0b01110, 0b10001, 0b10000, 0b10111,
            0b10001, 0b10001, 0b01110
        },

        // H
        {
            0b10001, 0b10001, 0b10001, 0b11111,
            0b10001, 0b10001, 0b10001
        },

        // I
        {
            0b01110, 0b00100, 0b00100, 0b00100,
            0b00100, 0b00100, 0b01110
        },

        // J
        {
            0b00111, 0b00010, 0b00010, 0b00010,
            0b00010, 0b10010, 0b01100
        },

        // K
        {
            0b10001, 0b10010, 0b10100, 0b11000,
            0b10100, 0b10010, 0b10001
        },

        // L
        {
            0b10000, 0b10000, 0b10000, 0b10000,
            0b10000, 0b10000, 0b11111
        },

        // M
        {
            0b10001, 0b11011, 0b10101, 0b10001,
            0b10001, 0b10001, 0b10001
        },

        // N
        {
            0b10001, 0b10001, 0b11001, 0b10101,
            0b10011, 0b10001, 0b10001
        },

        // O
        {
            0b01110, 0b10001, 0b10001, 0b10001,
            0b10001, 0b10001, 0b01110
        },

        // P
        {
            0b11110, 0b10001, 0b10001, 0b11110,
            0b10000, 0b10000, 0b10000
        },

        // Q
        {
            0b01110, 0b10001, 0b10001, 0b10001,
            0b10101, 0b10010, 0b01101
        },

        // R
        {
            0b11110, 0b10001, 0b10001, 0b11110,
            0b10100, 0b10010, 0b10001
        },

        // S
        {
            0b01110, 0b10001, 0b10000, 0b01110,
            0b00001, 0b10001, 0b01110
        },

        // T
        {
            0b11111, 0b00100, 0b00100, 0b00100,
            0b00100, 0b00100, 0b00100
        },

        // U
        {
            0b10001, 0b10001, 0b10001, 0b10001,
            0b10001, 0b10001, 0b01110
        },

        // V
        {
            0b10001, 0b10001, 0b10001, 0b10001,
            0b10001, 0b01010, 0b00100
        },

        // W
        {
            0b10001, 0b10001, 0b10001, 0b10001,
            0b10101, 0b11011, 0b10001
        },

        // X
        {
            0b10001, 0b10001, 0b01010, 0b00100,
            0b01010, 0b10001, 0b10001
        },

        // Y
        {
            0b10001, 0b10001, 0b01010, 0b00100,
            0b00100, 0b00100, 0b00100
        },

        // Z
        {
            0b11111, 0b00001, 0b00010, 0b00100,
            0b01000, 0b10000, 0b11111
        }
    };

    // --------------------------------------------------
    // Variable-width punctuation
    // --------------------------------------------------

    constexpr uint8_t Space[7] =
    {
        0, 0, 0, 0, 0, 0, 0
    };

    // Width: 5
    constexpr uint8_t Sun[7] =
    {
        0b00100, 0b10101, 0b01110, 0b11111, 0b01110, 0b10101, 0b00100
    };

    // Width: 1
    constexpr uint8_t Colon[7] =
    {
        0, 0, 1, 0, 0, 1, 0
    };

    // Width: 1
    constexpr uint8_t Period[7] =
    {
        0, 0, 0, 0, 0, 0, 1
    };

    // Width: 2
    constexpr uint8_t Comma[7] =
    {
        0, 0, 0, 0, 0, 0b01, 0b10
    };

    // Width: 3
    constexpr uint8_t Minus[7] =
    {
        0, 0, 0, 0b111, 0, 0, 0
    };

    // Width: 3
    constexpr uint8_t Plus[7] =
    {
        0, 0, 0b010, 0b111, 0b010, 0, 0
    };

    // Width: 3
    constexpr uint8_t Degree[7] =
    {
        0b010,
        0b101,
        0b010,
        0,
        0,
        0,
        0
    };

    // Width: 5
    constexpr uint8_t Copyright[7] =
    {
        0x0E, 0x11, 0x17, 0x15, 0x17, 0x11, 0x0E
    };

    // Width: 1
    constexpr uint8_t Exclamation[7] =
    {
        1, 1, 1, 1, 1, 0, 1
    };

    // Width: 3
    constexpr uint8_t VerticalBar[7] =
    {
        0b010, 0b010, 0b010, 0b010, 0b010, 0b010, 0b010
    };

    // Width: 5
    constexpr uint8_t Question[7] =
    {
        0b01110,
        0b10001,
        0b00001,
        0b00110,
        0b00100,
        0,
        0b00100
    };

    // Width: 5
    constexpr uint8_t Percent[7] =
    {
        0b00000,
        0b10001,
        0b00010,
        0b00100,
        0b01000,
        0b10001,
        0b00000
    };

    // Width: 5
    constexpr uint8_t Slash[7] =
    {
        0b00000,
        0b00001,
        0b00010,
        0b00100,
        0b01000,
        0b10000,
        0b00000
    };

    // Width: 5
    constexpr uint8_t Underscore[7] =
    {
        0, 0, 0, 0, 0, 0, 0b11111
    };

    // Width: 3
    constexpr uint8_t Equals[7] =
    {
        0, 0, 0b111, 0, 0b111, 0, 0
    };

    // Width: 3
    constexpr uint8_t Apostrophe[7] =
    {
        0b010, 0b010, 0b100, 0, 0, 0, 0
    };

    // Width: 5
    constexpr uint8_t House[7] =
    {
        0b00100,
        0b01110,
        0b11111,
        0b10001,
        0b10101,
        0b10101,
        0b11111
    };

    // Width: 5
    constexpr uint8_t Tree[7] =
    {
        0b00100,
        0b01110,
        0b11111,
        0b01110,
        0b11111,
        0b00100,
        0b00100
    };    
}

// --------------------------------------------------
// Font properties
// --------------------------------------------------

uint8_t Font5x7::height() const
{
    return 7;
}

uint8_t Font5x7::spacing() const
{
    return GlyphSpacing;
}

// --------------------------------------------------
// Glyph lookup
// --------------------------------------------------

Glyph Font5x7::getGlyph(
    uint32_t codepoint
) const
{
    if (codepoint >= 'a' && codepoint <= 'z')
    {
        if (_preserveSetupCase)
        {
            for (std::size_t i = 0; i < sizeof(SetupLetters) - 1; ++i)
                if (codepoint == static_cast<uint32_t>(SetupLetters[i]))
                    return {5, SetupGlyphs[i]};
        }
        codepoint -= ('a' - 'A');
    }

    if (codepoint >= '0' && codepoint <= '9')
    {
        return {5, Digits[codepoint - '0']};
    }

    if (codepoint >= 'A' && codepoint <= 'Z')
    {
        return {5, Letters[codepoint - 'A']};
    }

    switch (codepoint)
    {
        case ' ':    return {3, Space};
        case ':':    return {1, Colon};
        case '.':    return {1, Period};
        case ',':    return {2, Comma};
        case '-':    return {3, Minus};
        case '+':    return {3, Plus};
        case '!':    return {1, Exclamation};
        case '|':    return {3, VerticalBar};
        case '?':    return {5, Question};
        case '%':    return {5, Percent};
        case '/':    return {5, Slash};
        case '_':    return {5, Underscore};
        case '=':    return {3, Equals};
        case '\'':   return {3, Apostrophe};

        // Unicode symbols
        case 0x00A9: return {5, Copyright};
        case 0x00B0: return {3, Degree};

        // Custom pictograms
        case FontSymbols::Sun:   return {5, Sun};
        case FontSymbols::House: return {5, House};
        case FontSymbols::Tree:  return {5, Tree};        

        // Unsupported character
        default:     return {5, Question};
    }
}
