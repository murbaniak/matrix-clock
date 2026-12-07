#pragma once

#include <cstdint>
#include <cstring>
#include <strings.h>

#include <mbedtls/base64.h>
#include <mbedtls/platform_util.h>

#include "../config/CredentialStorage.h"

namespace RestBasicAuth
{
    constexpr size_t MaxDecoded = 6 + CredentialStorage::MaxAdministratorPassword;
    constexpr size_t MaxHeader = 6 + 4 * ((MaxDecoded + 2) / 3);

    template<class Verify>
    bool verify(const char* header, size_t length, Verify verifyPassword)
    {
        if (length <= 6 || length > MaxHeader || strncasecmp(header, "Basic ", 6) != 0)
            return false;

        size_t start = 6;
        while (start < length && header[start] == ' ')
            ++start;
        const size_t encodedLength = length - start;
        if (!encodedLength || encodedLength % 4 != 0)
            return false;

        size_t padding = 0;
        for (size_t i = start; i < length; ++i)
        {
            const char c = header[i];
            if (c == '=' && i >= length - 2)
                ++padding;
            else if (padding || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                  (c >= '0' && c <= '9') || c == '+' || c == '/'))
                return false;
        }

        unsigned char decoded[MaxDecoded]{};
        size_t size = 0;
        bool valid = false;
        if (mbedtls_base64_decode(decoded, sizeof(decoded), &size,
                                  reinterpret_cast<const unsigned char*>(header + start), encodedLength) == 0)
        {
            // Re-encoding enforces canonical padding and unused bits.
            unsigned char canonical[MaxHeader - 6 + 1]{};
            size_t canonicalSize = 0;
            const bool canonicalEncoding =
                mbedtls_base64_encode(canonical, sizeof(canonical), &canonicalSize, decoded, size) == 0 &&
                canonicalSize == encodedLength && std::memcmp(canonical, header + start, encodedLength) == 0;
            mbedtls_platform_zeroize(canonical, sizeof(canonical));

            const auto* separator = static_cast<const unsigned char*>(std::memchr(decoded, ':', size));
            bool printable = true;
            for (size_t i = 0; i < size; ++i)
                printable &= decoded[i] >= 32 && decoded[i] != 127;

            if (canonicalEncoding && printable && separator && separator != decoded &&
                separator + 1 < decoded + size)
            {
                const bool administrator = separator == decoded + 5 && std::memcmp(decoded, "admin", 5) == 0;
                // Derive for either username outcome so a well-formed wrong username
                // and a wrong password take the same verification path.
                const bool passwordMatches = verifyPassword(separator + 1, decoded + size - separator - 1);
                valid = administrator && passwordMatches;
            }
        }
        mbedtls_platform_zeroize(decoded, sizeof(decoded));
        return valid;
    }
}
