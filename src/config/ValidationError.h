#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

enum class ValidationErrorCode : uint8_t
{
    None = 0,
    UnsupportedSchemaVersion,
    RequiredValueMissing,
    InvalidValue,
    ValueOutOfRange,
    InvalidEnumValue,
    InvalidString,
    InvalidArrayCount,
    InvalidOrdering,
    UnknownReference,
    ConflictingValues,
    InvalidJson,
    MissingProperty,
    UnknownProperty,
    InvalidType,
    OutOfMemory,
    JsonNestingLimitExceeded        
};

struct ValidationError
{
    ValidationErrorCode code =
        ValidationErrorCode::None;

    char path[
        ConfigurationLimits::MaxValidationPathLength + 1
    ]{};

    char message[
        ConfigurationLimits::MaxValidationMessageLength + 1
    ]{};
};