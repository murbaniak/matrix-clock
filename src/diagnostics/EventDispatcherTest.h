#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class EventDispatcherTest
{
public:
    static Diagnostics::Result run();
};

#endif
