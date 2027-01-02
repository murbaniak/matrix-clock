#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../config/DateViewConfig.h"
#include "../services/DateTimeData.h"

class DateView : public View, public SchedulerEventListener
{
public:
    DateView() = default;

    void configure(const DateViewConfig& config, DateFormat format = DateFormat::DayMonth, uint64_t nowMs = 0);

    const char* name() const override;

    void onNotification(const NotificationContext& notification) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    DateViewConfig _config{};
    DateFormat _format = DateFormat::DayMonth;

    DateTimeData _dateTime{};
};
