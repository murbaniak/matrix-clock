#pragma once

#include "HumidityView.h"
#include "../events/EventListener.h"

class OutdoorHumidityView final : public HumidityView, public EventListener
{
public:
    const char* name() const override;
    void onEvent(const Event& event) override;
};
