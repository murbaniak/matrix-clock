#pragma once

#include "TemperatureView.h"

class OutdoorTemperatureView final : public TemperatureView
{
public:
    OutdoorTemperatureView();

    const char* name() const override;
    void onEvent(const Event& event) override;
};
