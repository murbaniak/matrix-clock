#pragma once

#include "TemperatureView.h"
#include "../events/EventListener.h"

class IndoorTemperatureView final : public TemperatureView, public EventListener
{
public:
    IndoorTemperatureView();
    void onEvent(const Event& event) override;

    const char* name() const override;
};
