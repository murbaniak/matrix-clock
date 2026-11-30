#include "DateView.h"

#include "../graphics/Graphics.h"

DateView::DateView(const MatrixColor& color)
    : _color(color),
      _dateTime{}
{
}

const char* DateView::name() const
{
    return "Date";
}

void DateView::onEvent(const Event& event)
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

void DateView::render(
    Graphics& graphics,
    uint64_t /* nowMs */)
{
    if (!_dateTime.valid ||
        _dateTime.day < 1 ||
        _dateTime.day > 31 ||
        _dateTime.month < 1 ||
        _dateTime.month > 12)
    {
        graphics.drawTextCentered(
            1,
            "--.--",
            _color
        );

        return;
    }

    const char text[6] =
    {
        static_cast<char>('0' + _dateTime.day / 10),
        static_cast<char>('0' + _dateTime.day % 10),
        '.',
        static_cast<char>('0' + _dateTime.month / 10),
        static_cast<char>('0' + _dateTime.month % 10),
        '\0'
    };

    graphics.drawTextCentered(
        1,
        text,
        _color
    );
}