#pragma once

#include <cstdint>

#include "ApplicationConfig.h"
#include "ConfigurationDefaults.h"
#include "ConfigurationUpdateResult.h"
#include "ValidationResult.h"

class ViewRegistry;

class ConfigurationManager
{
public:
    ConfigurationManager() = default;

    ConfigurationManager(
        const ConfigurationManager&
    ) = delete;

    ConfigurationManager& operator=(
        const ConfigurationManager&
    ) = delete;

    bool begin(
        ConfigurationProfile profile,
        const ViewRegistry& viewRegistry,
        ValidationResult& result
    );

    bool isInitialized() const;

    uint32_t getRevision() const;

    bool getSnapshot(
        ApplicationConfig& config,
        uint32_t& revision
    ) const;

    ConfigurationUpdateResult replaceConfiguration(
        const ApplicationConfig& candidate,
        uint32_t expectedRevision,
        const ViewRegistry& viewRegistry,
        ValidationResult& result
    );    

private:
    ApplicationConfig _config{};

    uint32_t _revision = 0;

    bool _initialized = false;
};

