#include "ConfigurationStorage.h"

#include <Arduino.h>
#include <LittleFS.h>

bool ConfigurationStorage::begin()
{
    if (_available)
    {
        return true;
    }

    Serial.println(
        "[STORAGE] Mounting LittleFS..."
    );

    // Never format automatically.
    //
    // A mount failure must not destroy existing
    // configuration files.

    if (!LittleFS.begin(false))
    {
        Serial.println(
            "[STORAGE] LittleFS mount failed"
        );

        Serial.println(
            "[STORAGE] Persistent storage unavailable"
        );

        return false;
    }

    _available = true;

    Serial.println(
        "[STORAGE] LittleFS mounted successfully"
    );

    Serial.printf(
        "[STORAGE] Total: %u bytes\r\n",
        static_cast<unsigned>(getTotalBytes())
    );

    Serial.printf(
        "[STORAGE] Used:  %u bytes\r\n",
        static_cast<unsigned>(getUsedBytes())
    );

    Serial.printf(
        "[STORAGE] Free:  %u bytes\r\n",
        static_cast<unsigned>(getFreeBytes())
    );

    return true;
}

bool ConfigurationStorage::isAvailable() const
{
    return _available;
}

size_t ConfigurationStorage::getTotalBytes() const
{
    if (!_available)
    {
        return 0;
    }

    return LittleFS.totalBytes();
}

size_t ConfigurationStorage::getUsedBytes() const
{
    if (!_available)
    {
        return 0;
    }

    return LittleFS.usedBytes();
}

size_t ConfigurationStorage::getFreeBytes() const
{
    if (!_available)
    {
        return 0;
    }

    const size_t total = getTotalBytes();
    const size_t used = getUsedBytes();

    return used <= total
        ? total - used
        : 0;
}
