#pragma once

#include "View.h"
#include "../config/DisplayConfig.h"

class TelemetryService;

class PressureView final : public View
{
public:
    explicit PressureView(const TelemetryService& telemetry) : _telemetry(telemetry) {}
    const char* name() const override;
    void configure(const WeatherViewConfig& config, PressureUnit unit, uint64_t nowMs = 0);
    void render(Graphics& graphics, uint64_t nowMs) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    WeatherViewConfig _config{MatrixColors::White};
    PressureUnit _unit = PressureUnit::HPa;
    const TelemetryService& _telemetry;
};
