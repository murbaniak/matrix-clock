#include "ConfigurationColor.h"

#include <cstdio>
#include <cstring>

namespace
{
    struct NamedColor
    {
        const char* name;
        MatrixColor color;
    };

    // Canonical spellings precede their aliases for exact-match formatting.
    constexpr NamedColor Palette[] = {
        {"black", MatrixColors::Black},
        {"silver", {192, 192, 192}},
        {"gray", {128, 128, 128}},
        {"white", MatrixColors::White},
        {"maroon", {128, 0, 0}},
        {"red", MatrixColors::Red},
        {"purple", {128, 0, 128}},
        {"magenta", MatrixColors::Magenta},
        {"green", {0, 128, 0}},
        {"lime", MatrixColors::Green},
        {"olive", {128, 128, 0}},
        {"yellow", MatrixColors::Yellow},
        {"navy", {0, 0, 128}},
        {"blue", MatrixColors::Blue},
        {"teal", {0, 128, 128}},
        {"cyan", MatrixColors::Cyan},
        {"orange", {255, 165, 0}},
        {"amber", {255, 191, 0}},
        {"rgbwhite", MatrixColors::RGBWhite},
        {"aqua", MatrixColors::Cyan},
        {"fuchsia", MatrixColors::Magenta}
    };

    char lowerAscii(char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
    }

    bool matchesName(const char* text, const char* name)
    {
        while (*text && lowerAscii(*text) == *name)
        {
            ++text;
            ++name;
        }
        return *text == '\0' && *name == '\0';
    }

    int decodeHexDigit(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        c = lowerAscii(c);
        return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    }
}

bool ConfigurationColor::parse(const char* text, MatrixColor& color)
{
    if (!text)
        return false;
    if (*text != '#')
    {
        for (const auto& named : Palette)
        {
            if (matchesName(text, named.name))
            {
                color = named.color;
                return true;
            }
        }
        return false;
    }

    if (std::strlen(text) != 9)
        return false;

    uint8_t channels[4];
    for (size_t i = 0; i < 4; ++i)
    {
        const int high = decodeHexDigit(text[1 + 2 * i]);
        const int low = decodeHexDigit(text[2 + 2 * i]);
        if (high < 0 || low < 0)
            return false;
        channels[i] = static_cast<uint8_t>((high << 4) | low);
    }
    color = {channels[0], channels[1], channels[2], channels[3]};
    return true;
}

void ConfigurationColor::format(const MatrixColor& color, Text& text)
{
    for (const auto& named : Palette)
    {
        if (color == named.color)
        {
            std::strcpy(text, named.name);
            return;
        }
    }
    std::snprintf(text, sizeof(text), "#%02X%02X%02X%02X",
                  static_cast<unsigned>(color.r), static_cast<unsigned>(color.g),
                  static_cast<unsigned>(color.b), static_cast<unsigned>(color.w));
}
