#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

inline void formatLocalAddress(uint32_t address, char* output, size_t size)
{
    if (!address)
    {
        std::snprintf(output, size, "DISCONNECTED");
        return;
    }

    std::snprintf(output, size, "%u.%u.%u.%u",
                  static_cast<unsigned>(address >> 24),
                  static_cast<unsigned>((address >> 16) & 255),
                  static_cast<unsigned>((address >> 8) & 255),
                  static_cast<unsigned>(address & 255));
}
