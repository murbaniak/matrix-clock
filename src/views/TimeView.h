#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../config/TimeViewConfig.h"
#include "../services/DateTimeData.h"

class TimeView : public View, public EventListener, public SchedulerEventListener
{
public:
    TimeView() = default;

    void configure(const TimeViewConfig& config, bool use24HourFormat = true, uint64_t nowMs = 0);

    const char* name() const override;

    void onEvent(const Event& event) override;
    void onNotification(const NotificationContext& notification) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    TimeViewConfig _config{};
    bool _use24HourFormat = true;

    DateTimeData _dateTime{};
};
