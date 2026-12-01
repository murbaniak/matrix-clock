#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../app/AppEvents.h"
#include "../config/TimeViewConfig.h"

class TimeView : public View, public EventListener
{
public:
    TimeView() = default;

    void configure(const TimeViewConfig& config);

    const char* name() const override;

    void onEvent(const Event& event) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    TimeViewConfig _config{};

    AppEvents::DateTimePayload _dateTime{};
};