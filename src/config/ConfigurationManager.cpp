#include <limits>

#include "ConfigurationManager.h"
#include "ConfigurationValidator.h"

bool ConfigurationManager::begin(
    ConfigurationProfile profile,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
)
{
    result.clear();

    if (_initialized)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "configuration",
            "ConfigurationManager is already initialized"
        );

        return false;
    }

    if (profile != ConfigurationProfile::Production &&
        profile != ConfigurationProfile::Wokwi)
    {
        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            "configuration.profile",
            "Unsupported configuration profile"
        );

        return false;
    }

    ConfigurationDefaults::apply(
        _config,
        profile
    );

    if (!ConfigurationValidator::validate(
            _config,
            viewRegistry,
            result))
    {
        return false;
    }

    _revision = 1;
    _initialized = true;

    return true;
}

bool ConfigurationManager::isInitialized() const
{
    return _initialized;
}

uint32_t ConfigurationManager::getRevision() const
{
    return _revision;
}

bool ConfigurationManager::getSnapshot(
    ApplicationConfig& config,
    uint32_t& revision
) const
{
    if (!_initialized)
    {
        return false;
    }

    config = _config;
    revision = _revision;

    return true;
}

ConfigurationUpdateResult
ConfigurationManager::replaceConfiguration(
    const ApplicationConfig& candidate,
    uint32_t expectedRevision,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
)
{
    result.clear();

    if (!_initialized)
    {
        return ConfigurationUpdateResult::NotInitialized;
    }

    if (expectedRevision != _revision)
    {
        return ConfigurationUpdateResult::RevisionConflict;
    }

    if (!ConfigurationValidator::validate(
            candidate,
            viewRegistry,
            result))
    {
        return ConfigurationUpdateResult::ValidationFailed;
    }

    if (_revision ==
        std::numeric_limits<uint32_t>::max())
    {
        return ConfigurationUpdateResult::RevisionExhausted;
    }

    // Commit only after all checks have succeeded.

    _config = candidate;

    ++_revision;

    return ConfigurationUpdateResult::Success;
}