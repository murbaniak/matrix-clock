#pragma once

#include <cstdint>

enum class ConfigurationUpdateResult : uint8_t
{
    Success = 0,
    NotInitialized,
    RevisionConflict,
    ValidationFailed,
    RevisionExhausted,
    PersistenceFailed,
    InvalidCredentials,
    ResetPending,
    ResourceUnavailable,
    OperationConflict
};
