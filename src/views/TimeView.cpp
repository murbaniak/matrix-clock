#include "TimeView.h"

#include "../graphics/Graphics.h"

TimeView::TimeView(const MatrixColor& color)
    : _color(color),
      _dateTime{}
{
}

const char* TimeView::name() const
{
    return "Time";
}

void TimeView::onEvent(const Event& event)
{
    if (event.id() != AppEvents::DateTimeChanged)
    {
        return;
    }

    AppEvents::DateTimePayload data{};

    if (!event.getPayload(data))
    {
        return;
    }

    _dateTime = data;
}

void TimeView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    if (!_dateTime.valid ||
        _dateTime.hour > 23 ||
        _dateTime.minute > 59)
    {
        constexpr int16_t digitPositions[] =
        {
            1, 7, 15, 21
        };

        for (const int16_t x : digitPositions)
        {
            for (int16_t i = 0; i < 5; ++i)
            {
                graphics.drawPixel(x + i, 4, _color);
            }
        }

        graphics.drawPixel(13, 3, _color);
        graphics.drawPixel(13, 6, _color);

        return;
    }

    const char text[6] =
    {
        static_cast<char>('0' + _dateTime.hour / 10),
        static_cast<char>('0' + _dateTime.hour % 10),
        ':',
        static_cast<char>('0' + _dateTime.minute / 10),
        static_cast<char>('0' + _dateTime.minute % 10),
        '\0'
    };

    graphics.drawTextCentered(1, text, _color);

    const bool colonVisible =
        (nowMs % 1000ULL) < 500ULL;

    if (!colonVisible)
    {
        graphics.drawVerticalLine(
            13, 1, 7, MatrixColors::Black);
    }
}