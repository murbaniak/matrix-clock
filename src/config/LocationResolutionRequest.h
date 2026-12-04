#pragma once

#include "LocationConfig.h"

struct LocationResolutionRequest
{
    LocationConfig location;
    uint32_t timeoutMs = 0;
    uint64_t generation = 0;
};
