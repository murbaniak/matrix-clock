#pragma once

#include "TemperatureView.h"

class IndoorTemperatureView final : public TemperatureView
{
public:
    IndoorTemperatureView();
    void onEvent(const Event& event) override;

    const char* name() const override;
};
