
#pragma once

#include "View.h"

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
        int initialTemperature
    );

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    TemperatureSource _source;
    int _temperature;
};
