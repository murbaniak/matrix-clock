#include "DateView.h"
#include "../app/AppTopics.h"
#include "../events/DeliveryContexts.h"
#include "../graphics/Graphics.h"

void DateView::configure(
    const DateViewConfig& config, DateFormat format, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        _format != format)
        _scroller.activate(nowMs, true);
    _config = config;
    _format = format;
}

const char* DateView::name() const
{
    return "Date";
}

void DateView::onNotification(const NotificationContext& notification)
{
    if (notification.topic() != AppTopics::DateTimeChanged)
        return;

    if (const auto* data = notification.get<DateTimeData>())
        _dateTime = *data;
}

void DateView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    if (!_dateTime.valid)
    {
        drawContent(graphics, "--.--", 1, nowMs);

        return;
    }

    uint8_t first;
    uint8_t second;

    if (_format == DateFormat::MonthDay)
    {
        first = _dateTime.month;
        second = _dateTime.day;
    }
    else
    {
        first = _dateTime.day;
        second = _dateTime.month;
    }

    char text[6];

    text[0] = '0' + first / 10;
    text[1] = '0' + first % 10;
    text[2] = '.';
    text[3] = '0' + second / 10;
    text[4] = '0' + second % 10;
    text[5] = '\0';

    drawContent(graphics, text, 1, nowMs);
}
