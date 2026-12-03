#pragma once

#include "DiagnosticsConfig.h"

#if DIAGNOSTICS_LEVEL >= 1

#pragma once

class PowerLimiterTest
{
public:
    static bool run();
};

#endif
