#pragma once

#include "TemperatureView.h"

class TelemetryService;

class OutdoorTemperatureView final : public TemperatureView
{
public:
    explicit OutdoorTemperatureView(const TelemetryService& telemetry);

    const char* name() const override;
    void render(Graphics& graphics, uint64_t nowMs) override;

private:
    const TelemetryService& _telemetry;
};
