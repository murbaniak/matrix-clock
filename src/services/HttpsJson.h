#pragma once

#include <ArduinoJson.h>

#include "FetchResult.h"

FetchResult fetchOpenMeteoJson(
    const char* url, uint32_t timeoutMs, JsonDocument& document);
