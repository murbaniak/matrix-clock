#pragma once

class ConfigurationStorage;
class CredentialStorage;
class DateTimeService;
class WeatherService;

namespace Diagnostics
{
    void reportBasic(
        const ConfigurationStorage& storage,
        const CredentialStorage& credentials,
        const DateTimeService& dateTime,
        const WeatherService& weather
    );
}
