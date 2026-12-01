#include "ValidationResult.h"

#include <cstdio>

void ValidationResult::clear()
{
    _errorCount = 0;
    _totalErrorCount = 0;
}

void ValidationResult::addError(
    ValidationErrorCode code,
    const char* path,
    const char* message
)
{
    ++_totalErrorCount;

    if (_errorCount >= capacity())
    {
        return;
    }

    auto& error = _errors[_errorCount];

    error.code = code;

    std::snprintf(
        error.path,
        sizeof(error.path),
        "%s",
        path != nullptr ? path : ""
    );

    std::snprintf(
        error.message,
        sizeof(error.message),
        "%s",
        message != nullptr ? message : ""
    );

    ++_errorCount;
}

bool ValidationResult::isValid() const
{
    return _totalErrorCount == 0;
}

bool ValidationResult::isTruncated() const
{
    return _totalErrorCount > _errorCount;
}

size_t ValidationResult::errorCount() const
{
    return _errorCount;
}

size_t ValidationResult::totalErrorCount() const
{
    return _totalErrorCount;
}

const ValidationError* ValidationResult::getError(
    size_t index
) const
{
    if (index >= _errorCount)
    {
        return nullptr;
    }

    return &_errors[index];
}