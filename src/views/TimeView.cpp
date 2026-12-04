#include "TimeView.h"
#include "../graphics/Graphics.h"

void TimeView::configure(
    const TimeViewConfig& config)
{
    _config = config;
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

    AppEvents::DateTimePayload payload{};

    if (event.getPayload(payload))
    {
        _dateTime = payload;
    }
}

void TimeView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    const MatrixColor color = foregroundColor();

    if (!_dateTime.valid)
    {
        graphics.drawHorizontalLine(1, 4, 5, color);
        graphics.drawHorizontalLine(7, 4, 5, color);
        graphics.drawHorizontalLine(15, 4, 5, color);
        graphics.drawHorizontalLine(21, 4, 5, color);

        graphics.drawPixel(13, 3, color);
        graphics.drawPixel(13, 6, color);

        return;
    }

    uint8_t hour = _dateTime.hour;
    const uint8_t minute = _dateTime.minute;

    if (!_config.use24HourFormat)
    {
        hour %= 12;

        if (hour == 0)
        {
            hour = 12;
        }
    }

    char text[6];

    text[0] = '0' + hour / 10;
    text[1] = '0' + hour % 10;
    text[2] = ':';
    text[3] = '0' + minute / 10;
    text[4] = '0' + minute % 10;
    text[5] = '\0';

    graphics.drawTextCentered(
        1,
        text,
        color
    );

    if (_config.blinkColon &&
        (nowMs % 1000ULL) >= 500ULL)
    {
        graphics.drawVerticalLine(
            13,
            1,
            7,
            backgroundColor()
        );
    }
}