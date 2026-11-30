
#include "ClockView.h"

#include <cstdio>

ClockView::ClockView(
    uint8_t initialHour,
    uint8_t initialMinute,
    const MatrixColor& color
)
    : _initialSeconds(
          initialHour * 3600UL +
          initialMinute * 60UL
      ),
      _color(color)
{
}

const char* ClockView::name() const
{
    return "Clock";
}

void ClockView::render(
    Graphics& graphics,
    uint64_t nowMs
)
{
    const uint32_t seconds =
        (_initialSeconds + nowMs / 1000ULL)
        % 86400ULL;

    const unsigned hour =
        seconds / 3600;

    const unsigned minute =
        (seconds / 60) % 60;

    char text[6];

    snprintf(
        text,
        sizeof(text),
        "%02u:%02u",
        hour,
        minute
    );

    graphics.drawTextCentered(
        1,
        text,
        _color
    );

    // Blink the colon every 500 ms.
    const bool colonVisible =
        (nowMs % 1000ULL) < 500ULL;

    if (!colonVisible)
    {
        graphics.drawVerticalLine(
            13,
            1,
            7,
            MatrixColors::Black
        );
    }
}
