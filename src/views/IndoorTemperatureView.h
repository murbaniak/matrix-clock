#pragma once

#include "TemperatureView.h"

class IndoorTemperatureView final : public TemperatureView
{
public:
    explicit IndoorTemperatureView(float simulatedCelsius = 23.0f);

    const char* name() const override;
};
