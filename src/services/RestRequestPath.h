#pragma once

#include <cstring>

namespace RestRequestPath
{
    // Native URI dispatch matches the path before the query string.
    inline bool matches(const char* uri, const char* path)
    {
        const auto length = std::strcspn(uri, "?");
        return length == std::strlen(path) && std::strncmp(uri, path, length) == 0;
    }
}
