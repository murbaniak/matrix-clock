#pragma once

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

class ConfigurationStorage;

class ConfigurationStorageTest
{
public:
    static bool run(
        ConfigurationStorage& storage
    );
};

#endif
