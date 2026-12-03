
#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class ViewRegistry;

class ConfigurationSerializerTest
{
public:
    static Diagnostics::Result run(const ViewRegistry& registry);

private:
    ConfigurationSerializerTest() = delete;
};

#endif
