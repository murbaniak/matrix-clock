#pragma once

#include <stddef.h>

class ConfigurationStorage
{
public:
    ConfigurationStorage() = default;

    bool begin();

    bool isAvailable() const;

    size_t getTotalBytes() const;
    size_t getUsedBytes() const;
    size_t getFreeBytes() const;

private:
    bool _available = false;
};
