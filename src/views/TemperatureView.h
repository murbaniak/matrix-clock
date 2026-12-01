#pragma once

#include "View.h"
#include "../config/TemperatureViewConfig.h"

enum class TemperatureSource : uint8_t
{
    Indoor,
    Outdoor
};

class TemperatureView : public View
{
public:
    TemperatureView(
        TemperatureSource source,
        float initialTemperature
    );

    void configure(
        const TemperatureViewConfig& config
    );

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    TemperatureSource _source;
    float _temperatureCelsius;

    TemperatureViewConfig _config{};
};