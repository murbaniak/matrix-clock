#pragma once

#include <cstddef>

#include "ValidationError.h"

class ValidationResult
{
public:
    void clear();

    void addError(
        ValidationErrorCode code,
        const char* path,
        const char* message
    );

    bool isValid() const;

    bool isTruncated() const;

    size_t errorCount() const;

    size_t totalErrorCount() const;

    const ValidationError* getError(
        size_t index
    ) const;

    static constexpr size_t capacity()
    {
        return ConfigurationLimits::MaxValidationErrors;
    }

private:
    ValidationError _errors[
        ConfigurationLimits::MaxValidationErrors
    ]{};

    size_t _errorCount = 0;

    size_t _totalErrorCount = 0;
};