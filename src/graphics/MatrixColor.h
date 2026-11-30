#pragma once

#include <cstdint>

struct MatrixColor
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t w;

    constexpr MatrixColor(
        uint8_t red   = 0,
        uint8_t green = 0,
        uint8_t blue  = 0,
        uint8_t white = 0
    )
        : r(red),
          g(green),
          b(blue),
          w(white)
    {
    }

    constexpr bool operator==(const MatrixColor& other) const
    {
        return r == other.r &&
               g == other.g &&
               b == other.b &&
               w == other.w;
    }

    constexpr bool operator!=(const MatrixColor& other) const
    {
        return !(*this == other);
    }

    MatrixColor scaled(uint8_t brightness) const
    {
        return MatrixColor(
            scaleChannel(r, brightness),
            scaleChannel(g, brightness),
            scaleChannel(b, brightness),
            scaleChannel(w, brightness)
        );
    }

private:
    static uint8_t scaleChannel(
        uint8_t value,
        uint8_t brightness
    )
    {
        return static_cast<uint8_t>(
            (static_cast<uint16_t>(value) *
             brightness + 127) / 255
        );
    }
};

static_assert(
    sizeof(MatrixColor) == 4,
    "MatrixColor must occupy exactly four bytes"
);

namespace MatrixColors
{
    constexpr MatrixColor Black   (0,   0,   0,   0);
    constexpr MatrixColor Red     (255, 0,   0,   0);
    constexpr MatrixColor Green   (0,   255, 0,   0);
    constexpr MatrixColor Blue    (0,   0,   255, 0);
    constexpr MatrixColor White   (0,   0,   0,   255);

    constexpr MatrixColor Yellow  (255, 255, 0,   0);
    constexpr MatrixColor Cyan    (0,   255, 255, 0);
    constexpr MatrixColor Magenta (255, 0,   255, 0);
    constexpr MatrixColor Orange  (255, 128, 0,   0);

    constexpr MatrixColor RGBWhite(255, 255, 255, 0);

    constexpr MatrixColor IndoorTemperature(
        255, 189, 96, 0
    );

    constexpr MatrixColor OutdoorTemperature(
        89, 186, 255, 0
    );
}

