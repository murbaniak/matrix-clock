#pragma once

#include "View.h"
#include "../config/DisplayConfig.h"

#include <cmath>

class HumidityView : public View
{
public:
    void configure(const WeatherViewConfig& config, uint64_t nowMs = 0);
    void render(Graphics& graphics, uint64_t nowMs) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

    void setHumidity(float percent) { _percent = percent; }
    void setUnavailable() { _percent = NAN; }

private:
    WeatherViewConfig _config{MatrixColors::White};
    float _percent = NAN;
};
