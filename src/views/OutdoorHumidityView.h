#pragma once

#include "HumidityView.h"

class TelemetryService;

class OutdoorHumidityView final : public HumidityView
{
public:
    explicit OutdoorHumidityView(const TelemetryService& telemetry) : _telemetry(telemetry) {}
    const char* name() const override;
    void render(Graphics& graphics, uint64_t nowMs) override;

private:
    const TelemetryService& _telemetry;
};
