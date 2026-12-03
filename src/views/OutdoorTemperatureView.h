#pragma once

#include "TemperatureView.h"
#include "../events/EventListener.h"

class OutdoorTemperatureView final : public TemperatureView, public EventListener
{
public:
    OutdoorTemperatureView();

    const char* name() const override;
    void onEvent(const Event& event) override;
};
