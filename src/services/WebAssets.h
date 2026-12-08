#pragma once

#include <cstddef>
#include "RestRequestPath.h"

namespace WebAssets
{
    struct Asset
    {
        const char* route;
        const char* file;
        const char* type;
    };

    inline constexpr Asset Files[] = {
        {"/", "/web/index.html", "text/html; charset=utf-8"},
        {"/web/styles.css", "/web/styles.css", "text/css; charset=utf-8"},
        {"/web/app.js", "/web/app.js", "text/javascript; charset=utf-8"}
    };
    inline constexpr size_t ChunkBytes = 1024;

    inline const Asset* find(const char* uri)
    {
        for (const auto& asset : Files)
            if (RestRequestPath::matches(uri, asset.route))
                return &asset;
        return nullptr;
    }

    template<typename File, typename Send>
    bool stream(File& file, size_t remaining, unsigned char (&buffer)[ChunkBytes], Send send)
    {
        while (remaining)
        {
            const auto requested = remaining < ChunkBytes ? remaining : ChunkBytes;
            const auto received = file.read(buffer, requested);
            if (received != requested || !send(buffer, received))
                return false;
            remaining -= received;
        }
        return true;
    }
}
