#pragma once

#include "DiagnosticsConfig.h"

class ConfigurationStorage;
class CredentialStorage;
class DateTimeService;
class ViewRegistry;

namespace Diagnostics
{
    void reportBasic(
        const ConfigurationStorage& storage,
        const CredentialStorage& credentials,
        const DateTimeService& dateTime
    );

#if DIAGNOSTICS_LEVEL >= 1
    enum class Result
    {
        Passed,
        Failed,
        Skipped,
        Incomplete,
        Count
    };

    void runRegression(const ViewRegistry& registry);
#endif
}
