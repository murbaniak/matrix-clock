
#pragma once

#include <Arduino.h>

#include "ApplicationConfig.h"
#include "ValidationResult.h"

class ConfigurationSerializer
{
public:
    static bool serialize(
        const ApplicationConfig& config,
        Print& output,
        bool pretty = true
    );

    static bool deserialize(
        Stream& input,
        ApplicationConfig& config,
        ValidationResult& result
    );

private:
    ConfigurationSerializer() = delete;
};
