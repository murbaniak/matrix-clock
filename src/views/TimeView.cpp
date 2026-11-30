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
        graphics.drawTextCentered(
            1,
            "--:--",
            _color
        );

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

    graphics.drawTextCentered(
        1,
        text,
        _color
    );

    // Blink the colon at 1 Hz with a 50% duty cycle.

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