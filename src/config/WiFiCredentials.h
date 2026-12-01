#pragma once

#include "ConfigurationLimits.h"

struct WiFiCredentials
{
    char password[
        ConfigurationLimits::MaxWiFiPasswordLength + 1
    ]{};
};