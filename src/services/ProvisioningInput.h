#pragma once

#include "../config/WiFiCredentials.h"
#include <cstring>

namespace ProvisioningInput
{
    // Addresses in host byte order. An AP association is checked separately.
    constexpr uint32_t Address = 0xc0a80401;
    constexpr bool acceptsPeer(uint32_t local, uint32_t peer, bool associated)
    {
        return associated && local == Address && peer > Address && peer < (Address | 255);
    }

    inline bool copy(const char* ssid, size_t ssidSize, const char* password, size_t passwordSize,
                     WiFiCredentials& out)
    {
        if (!ssid || !password || !ssidSize || ssidSize >= sizeof(out.ssid) ||
            passwordSize >= sizeof(out.password) || std::memchr(ssid, 0, ssidSize) ||
            std::memchr(password, 0, passwordSize))
            return false;
        out = {};
        std::memcpy(out.ssid, ssid, ssidSize);
        std::memcpy(out.password, password, passwordSize);
        return true;
    }
}
