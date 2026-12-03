#pragma once

#include <cstdint>

enum class FetchStatus
{
    Success,
    Retry,
    InvalidResponse,
    NoMatch,
    Ambiguous
};

struct FetchResult
{
    FetchStatus status;
    uint32_t retryAfterMs = 0;
    int httpStatus = 0;
};

