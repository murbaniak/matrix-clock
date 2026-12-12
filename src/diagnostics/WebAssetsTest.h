#pragma once

#include <initializer_list>
#include "../services/WebAssets.h"

namespace WebAssetsTest
{
    inline bool run()
    {
        using namespace WebAssets;
        if (find("/") != &Files[0] || find("/?reload=1") != &Files[0] ||
            find("/web/styles.css") != &Files[1] || find("/web/app.js") != &Files[2] ||
            std::strcmp(Files[0].file, "/web/index.html.gz") ||
            std::strcmp(Files[1].file, "/web/styles.css.gz") ||
            std::strcmp(Files[2].file, "/web/app.js.gz") ||
            std::strcmp(Files[0].type, "text/html; charset=utf-8") ||
            std::strcmp(Files[1].type, "text/css; charset=utf-8") ||
            std::strcmp(Files[2].type, "text/javascript; charset=utf-8"))
            return false;
        for (const auto* path : {"/web/", "/web/index.html", "/config.json", "/config.bak",
                                 "/web/../config.json", "/web/%2e%2e/config.json",
                                 "/web/app.js/extra", "/api/v1/config",
                                 "/web/index.html.gz", "/web/styles.css.gz", "/web/app.js.gz"})
            if (find(path))
                return false;

        const struct { const char* header; bool gzip; bool identity; } cases[] = {
            {nullptr, true, true}, {"", false, true}, {" \t ", false, true},
            {"br, GZip;Q=0.125", true, true}, {"gzip;q=0, *;q=1", false, true},
            {"gzip;q=0.000", false, true}, {"*;q=0, gzip;q=1.000", true, false},
            {"*;q=0", false, false}, {"*;q=0, Identity", false, true},
            {"gzip;q=1.001", false, true}, {"xgzip", false, true},
            {"gzip;q=0, gzip", false, true}, {"br, identity;q=0", false, false}
        };
        for (const auto& test : cases)
        {
            const auto result = acceptEncoding(test.header);
            if (result.gzip != test.gzip || result.identity != test.identity)
                return false;
        }

        struct Reader
        {
            size_t total = 0;
            unsigned reads = 0;
            bool fail = false;
            size_t read(unsigned char*, size_t requested)
            {
                ++reads;
                total += requested;
                return fail ? requested - 1 : requested;
            }
        };

        unsigned char buffer[ChunkBytes];
        size_t bytes = 0;
        unsigned sends = 0;
        const auto send = [&](const unsigned char* data, size_t size)
        {
            ++sends;
            bytes += size;
            return data == buffer && size <= ChunkBytes;
        };
        Reader complete;
        if (!stream(complete, ChunkBytes * 2 + 17, buffer, send) ||
            complete.reads != 3 || sends != 3 || bytes != complete.total ||
            bytes != ChunkBytes * 2 + 17)
            return false;

        Reader shortRead{0, 0, true};
        if (stream(shortRead, 20, buffer, send) || shortRead.reads != 1 || sends != 3)
            return false;

        Reader interrupted;
        return !stream(interrupted, ChunkBytes * 2, buffer,
                       [](const unsigned char*, size_t) { return false; }) &&
               interrupted.reads == 1;
    }
}
