#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class ConfigurationStorage;
class ViewRegistry;

class ConfigurationStorageTest
{
public:
    static Diagnostics::Result run(
        ConfigurationStorage& storage,
        const ViewRegistry& registry
    );
};

#endif
