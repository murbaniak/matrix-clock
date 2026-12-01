#pragma once

#include <cstdint>
#include "ApplicationConfig.h"

enum class ConfigurationProfile : uint8_t
{
    Production,
    Wokwi
};

class ConfigurationDefaults
{
public:
    static void apply(
        ApplicationConfig& config,
        ConfigurationProfile profile =
            ConfigurationProfile::Production
    );

private:
    ConfigurationDefaults() = delete;

    static void applyWokwiOverrides(
        ApplicationConfig& config
    );
};