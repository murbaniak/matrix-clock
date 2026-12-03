#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class ViewRegistry;

class ConfigurationTest
{
public:
    static Diagnostics::Result run(const ViewRegistry& registry);
};

#endif
