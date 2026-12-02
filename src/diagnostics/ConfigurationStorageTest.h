#pragma once

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

class ConfigurationStorage;
class ViewRegistry;

class ConfigurationStorageTest
{
public:
    static bool run(
        ConfigurationStorage& storage,
        const ViewRegistry& registry
    );
};

#endif
