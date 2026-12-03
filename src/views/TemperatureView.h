#pragma once

#include "View.h"
#include "../events/EventListener.h"
#include "../config/TemperatureViewConfig.h"

enum class TemperatureSource : uint8_t
{
    Indoor,
    Outdoor
};

class TemperatureView : public View, public EventListener
{
public:
    TemperatureView(
        TemperatureSource source,
        float initialTemperature = 0
    );

    void configure(
        const TemperatureViewConfig& config
    );

    void onEvent(const Event& event) override;

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    TemperatureSource _source;
    float _temperatureCelsius;
    bool _weatherAvailable = false;

    TemperatureViewConfig _config{};
};