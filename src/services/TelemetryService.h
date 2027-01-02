#pragma once

#include "../events/EventListener.h"
#include "TelemetrySnapshot.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#else
#include <mutex>
#endif

class TelemetryService final : public SchedulerEventListener
{
public:
    TelemetryService() = default;
    TelemetryService(const TelemetryService&) = delete;
    TelemetryService& operator=(const TelemetryService&) = delete;

    void onNotification(const NotificationContext& context) override;

    void configureWeather(bool enabled, uint32_t epoch);
    WeatherData weather() const;
    WeatherData weather(uint64_t now) const;
    AmbientLightData ambientLight() const;
    PresenceData presence() const;
    IndoorTemperatureData indoorTemperature() const;
    TelemetrySnapshot snapshot() const;

private:
    template<class T>
    void store(const NotificationContext& context, T TelemetrySnapshot::*field);

#if defined(ESP_PLATFORM)
    mutable portMUX_TYPE _mutex = portMUX_INITIALIZER_UNLOCKED;
#else
    mutable std::mutex _mutex;
#endif
    TelemetrySnapshot _snapshot{};
    bool _weatherEnabled = true;
    uint32_t _weatherEpoch = 0;
};
