#pragma once

#include "Diagnostics.h"

#if DIAGNOSTICS_LEVEL >= 1

class CredentialStorageTest
{
public:

    static Diagnostics::Result run();
};

#endif