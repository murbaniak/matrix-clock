#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class ViewRegistry;

class ConfigurationManagerTest
{
public:
    static Diagnostics::Result run(
        const ViewRegistry& registry
    );
};

#endif