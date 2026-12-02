#pragma once

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

class ConfigurationStorage;
class ViewRegistry;

class ConfigurationManagerTest
{
public:
    static bool run(
        ConfigurationStorage& storage,
        const ViewRegistry& registry
    );
};

#endif