#pragma once

#include "FetchResult.h"
#include "../config/LocationConfig.h"
#include <ArduinoJson.h>

class LocationResolver
{
public:
    static FetchResult resolve(const LocationConfig& query, uint32_t timeoutMs,
                               LocationConfig& location);
    static FetchStatus select(JsonVariantConst response, const LocationConfig& query,
                              LocationConfig& location);
};
