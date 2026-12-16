#pragma once

#include "View.h"
#include "../config/DisplayConfig.h"
#include "../events/EventListener.h"
#include "../services/WeatherData.h"

class WeatherView : public View, public EventListener
{
public:
    enum class Kind { Humidity, Pressure };
    explicit WeatherView(Kind kind) : _kind(kind), _config(MatrixColors::White) {}
    const char* name() const override;
    void configure(const DisplayConfig& display, uint64_t nowMs = 0);
    void onEvent(const Event& event) override;
    void render(Graphics& graphics, uint64_t nowMs) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    const Kind _kind;
    WeatherViewConfig _config;
    PressureUnit _unit = PressureUnit::HPa;
    float _value = NAN;
    PressureTrend _trend = PressureTrend::Unknown;
};
