#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../app/AppEvents.h"
#include "../config/TimeViewConfig.h"

class TimeView : public View, public EventListener
{
public:
    TimeView() = default;

    void configure(const TimeViewConfig& config, bool use24HourFormat = true, uint64_t nowMs = 0);

    const char* name() const override;

    void onEvent(const Event& event) override;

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

    AppEvents::DateTimePayload _dateTime{};
};