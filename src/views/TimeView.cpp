#include "TimeView.h"
#include "ClockHour.h"
#include "../app/AppEvents.h"
#include "../app/AppTopics.h"
#include "../events/DeliveryContexts.h"
#include "../graphics/Graphics.h"

void TimeView::configure(
    const TimeViewConfig& config, bool use24HourFormat, uint64_t nowMs)
{
    if (!(_config.appearance.presentation == config.appearance.presentation) ||
        _use24HourFormat != use24HourFormat)
        _scroller.activate(nowMs, true);
    _config = config;
    _use24HourFormat = use24HourFormat;
}

const char* TimeView::name() const
{
    return "Time";
}

void TimeView::onEvent(const Event& event)
{
    if (event.id() == AppEvents::SettingsUpdated)
    {
        SettingsResult result;
        if (event.getPayload(result))
        {
            _config.blinkColon = result.values.blinkColon;
            _use24HourFormat = result.values.use24HourFormat;
        }
    }
}

void TimeView::onNotification(const NotificationContext& notification)
{
    if (notification.topic() != AppTopics::DateTimeChanged)
        return;

    if (const auto* data = notification.get<DateTimeData>())
        _dateTime = *data;
}

void TimeView::render(
    Graphics& graphics,
    uint64_t nowMs)
{
    const MatrixColor color = foregroundColor();

    if (!_dateTime.valid)
    {
        const int16_t x = _scroller.position(25, FrameBuffer::Width, 0,
                                             _config.appearance.presentation, nowMs).x;
        graphics.drawHorizontalLine(x + 0, 4, 5, color);
        graphics.drawHorizontalLine(x + 6, 4, 5, color);
        graphics.drawHorizontalLine(x + 14, 4, 5, color);
        graphics.drawHorizontalLine(x + 20, 4, 5, color);

        graphics.drawPixel(x + 12, 3, color);
        graphics.drawPixel(x + 12, 6, color);

        return;
    }

    const uint8_t hour = clockHour(_dateTime.hour, _use24HourFormat);
    const uint8_t minute = _dateTime.minute;

    const char hours[] = {char('0' + hour / 10), char('0' + hour % 10), '\0'};
    const char minutes[] = {char('0' + minute / 10), char('0' + minute % 10), '\0'};
    const bool colonVisible = !_config.blinkColon || nowMs % 1000ULL < 500ULL;
    const ContentRun runs[] = {
        {hours, color},
        {nullptr, color, ':', colonVisible},
        {minutes, color}
    };
    graphics.drawContent(0, FrameBuffer::Width, 1, runs, 3, _scroller,
                         _config.appearance.presentation, nowMs);
}
