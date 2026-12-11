#pragma once

#include "ConfigurationLimits.h"

struct LocationConfig
{
    char countryCode[3] = "CH";
    char searchTerm[ConfigurationLimits::MaxLocationSearchTermLength + 1] = "8001";
    char name[ConfigurationLimits::MaxLocationNameLength + 1]{};
    double latitude = 0;
    double longitude = 0;
    bool resolved = false;
};

bool validCoordinates(double latitude, double longitude);
bool validLocationName(const char* text);
