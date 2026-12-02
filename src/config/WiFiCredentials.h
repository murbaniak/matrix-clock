#pragma once

#include "ConfigurationLimits.h"

struct WiFiCredentials
{
    char ssid[
        ConfigurationLimits::MaxSsidLength + 1
    ]{};

    char password[
        ConfigurationLimits::MaxWiFiPasswordLength + 1
    ]{};
};