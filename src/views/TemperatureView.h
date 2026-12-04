#pragma once

#include "View.h"
#include "../config/TemperatureViewConfig.h"

class TemperatureView : public View
{
public:
    void configure(
        const TemperatureViewConfig& config
    );

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

    TemperatureView(uint32_t icon, const MatrixColor& color);

    void setTemperature(float celsius);
    void setUnavailable();

private:
    const uint32_t _icon;
    float _temperatureCelsius = 0;
    bool _available = false;
    TemperatureViewConfig _config{};
};
