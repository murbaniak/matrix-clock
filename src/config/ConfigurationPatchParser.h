#pragma once

#include <ArduinoJson.h>
#include <stddef.h>

namespace ConfigurationPatchParser
{
    constexpr size_t MaxPayloadSize = 4096;

    enum class Error { Success, TooLarge, MalformedJson, NoMemory, IncompleteObject };

    struct Result
    {
        Error error;
        size_t members;
    };

    // Parses a complete JSON object into the caller's document. The member
    // count includes nested members and duplicates in the original payload.
    Result parse(const char* payload, size_t length, JsonDocument& document);
}
