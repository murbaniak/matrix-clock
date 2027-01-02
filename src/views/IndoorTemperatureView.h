#pragma once

#include "TemperatureView.h"
#include "../display/MeasurementFreshness.h"

class TelemetryService;

class IndoorTemperatureView final : public TemperatureView
{
public:
    explicit IndoorTemperatureView(const TelemetryService& telemetry);
    void configureSensor(const TemperatureSensorConfig& config)
    {
        _policy = {config.enabled, config.staleTimeoutMs};
    }
    void render(Graphics& graphics, uint64_t nowMs) override;
    void onEvent(const Event& event) override;

    const char* name() const override;

private:
    const TelemetryService& _telemetry;
    MeasurementFreshness::StreamPolicy _policy{true, TemperatureSensorConfig{}.staleTimeoutMs};
};
