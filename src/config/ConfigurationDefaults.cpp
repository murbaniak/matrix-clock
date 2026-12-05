#include "ConfigurationDefaults.h"

#include <cstring>

void ConfigurationDefaults::apply(
    ApplicationConfig& config,
    ConfigurationProfile profile
)
{
    config = ApplicationConfig{};
    config.sensors.presence.inactivityTimeoutMs = presenceInactivityTimeoutMs(profile);

    if (profile == ConfigurationProfile::Wokwi)
    {
        applyWokwiOverrides(config);
    }
}

void ConfigurationDefaults::applyWokwiOverrides(
    ApplicationConfig& config
)
{
    auto& wifi = config.services.wifi;

    wifi.enabled = true;

    std::strcpy(wifi.ssid, "Wokwi-GUEST");

    wifi.channel = 6;

    auto& brightness = config.display.brightness;

    brightness.manualPercent = 100;
}
