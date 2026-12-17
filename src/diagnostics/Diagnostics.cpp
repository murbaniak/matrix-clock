#include "Diagnostics.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>

#include "../config/ConfigurationStorage.h"
#include "../config/CredentialStorage.h"
#include "../services/DateTimeService.h"
#include "../services/WeatherService.h"

void Diagnostics::reportBasic(
    const ConfigurationStorage& storage,
    const CredentialStorage& credentials,
    const DateTimeService& dateTime,
    const WeatherService& weather)
{
    Serial.printf(
        "[HEALTH] Uptime: %llu s, heap: %u bytes free (%u minimum), "
        "calling task stack: %u bytes minimum free\r\n",
        static_cast<unsigned long long>(esp_timer_get_time() / 1000000),
        static_cast<unsigned>(ESP.getFreeHeap()),
        static_cast<unsigned>(ESP.getMinFreeHeap()),
        static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr))
    );

    Serial.printf(
        "[HEALTH] LittleFS: %s, %u/%u bytes free, credential storage: %s\r\n",
        storage.isAvailable() ? "available" : "unavailable",
        static_cast<unsigned>(storage.getFreeBytes()),
        static_cast<unsigned>(storage.getTotalBytes()),
        credentials.isAvailable() ? "available" : "unavailable"
    );

    Serial.printf(
        "[HEALTH] Wi-Fi: %s, time: %s\r\n",
        WiFi.status() == WL_CONNECTED ? "connected" : "disconnected",
        dateTime.getMode() == DateTimeMode::Simulated ? "simulated" :
        dateTime.hasSynchronized() ? "NTP synchronized" : "NTP awaiting sync"
    );
    weather.reportHealth();
}
