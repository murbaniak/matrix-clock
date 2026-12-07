#pragma once

#include "../services/RestBasicAuth.h"

namespace RestBasicAuthTest
{
    inline bool run()
    {
        unsigned calls = 0;
        const auto verify = [&](const uint8_t* password, size_t size)
        {
            ++calls;
            return size == 4 && std::memcmp(password, "test", size) == 0;
        };
        const auto accepts = [&](const char* header)
        {
            return RestBasicAuth::verify(header, std::strlen(header), verify);
        };

        char oversized[RestBasicAuth::MaxHeader + 2];
        std::memset(oversized, 'a', sizeof(oversized) - 1);
        oversized[sizeof(oversized) - 1] = '\0';
        std::memcpy(oversized, "Basic ", 6);
        if (accepts("") || accepts("Bearer YWRtaW46dGVzdA==") ||
            accepts("Basic YWRt!W46dGVzdA==") || accepts("Basic YWRtaW4=") ||
            accepts("Basic YWRtaW46") || accepts("Basic YWRtaW46dGVzdB==") ||
            accepts("Basic YWRtaW46AHRlc3Q=") || accepts(oversized) || calls != 0)
            return false;

        for (unsigned i = 0; i < 4; ++i)
            if (accepts("Basic Z3Vlc3Q6dGVzdA==") || accepts("Basic YWRtaW46d3Jvbmc=") ||
                !accepts("Basic YWRtaW46dGVzdA=="))
                return false;
        return calls == 12;
    }
}
