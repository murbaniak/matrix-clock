#include "OutdoorHumidityView.h"
#include "../services/TelemetryService.h"
#include <esp_timer.h>

const char* OutdoorHumidityView::name() const
{
    return "Outdoor humidity";
}

void OutdoorHumidityView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto sample = _telemetry.weather(static_cast<uint64_t>(esp_timer_get_time()) / 1000);
    if (sample.status == WeatherStatus::Valid)
        setHumidity(sample.humidityPercent);
    else
        setUnavailable();
    HumidityView::render(graphics, nowMs);
}
