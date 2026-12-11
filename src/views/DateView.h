#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../app/AppEvents.h"
#include "../config/DateViewConfig.h"

class DateView : public View, public EventListener
{
public:
    DateView() = default;

    void configure(const DateViewConfig& config, DateFormat format = DateFormat::DayMonth, uint64_t nowMs = 0);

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
    DateViewConfig _config{};
    DateFormat _format = DateFormat::DayMonth;

    AppEvents::DateTimePayload _dateTime{};
};