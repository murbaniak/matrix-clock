#pragma once

#include <ArduinoJson.h>

#include "FetchResult.h"
#include <cstddef>

FetchResult fetchOpenMeteoJson(
    const char* url, uint32_t timeoutMs, std::size_t maxBodyBytes, JsonDocument& document);
