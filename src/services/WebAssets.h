#pragma once

#include <cstddef>
#include <string_view>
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
        {"/", "/web/index.html.gz", "text/html; charset=utf-8"},
        {"/web/styles.css", "/web/styles.css.gz", "text/css; charset=utf-8"},
        {"/web/app.js", "/web/app.js.gz", "text/javascript; charset=utf-8"}
    };
    inline constexpr size_t ChunkBytes = 1024;
    inline constexpr size_t MaxAcceptEncodingBytes = 128;

    struct Encoding
    {
        bool gzip;
        bool identity;
    };

    inline std::string_view trim(std::string_view value)
    {
        const auto start = value.find_first_not_of(" \t");
        return start == value.npos ? std::string_view{} :
            value.substr(start, value.find_last_not_of(" \t") - start + 1);
    }

    inline bool equalsToken(std::string_view token, std::string_view lower)
    {
        if (token.size() != lower.size())
            return false;
        for (size_t i = 0; i < token.size(); ++i)
        {
            const char ch = token[i];
            if ((ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch) != lower[i])
                return false;
        }
        return true;
    }

    inline bool positiveWeight(std::string_view parameter)
    {
        parameter = trim(parameter);
        if (parameter.size() < 3 || !equalsToken(parameter.substr(0, 1), "q") || parameter[1] != '=')
            return false;
        const auto weight = parameter.substr(2);
        if ((weight[0] != '0' && weight[0] != '1') ||
            (weight.size() > 1 && (weight[1] != '.' || weight.size() > 5)))
            return false;
        bool positive = weight[0] == '1';
        for (size_t i = 2; i < weight.size(); ++i)
        {
            if (weight[i] < '0' || weight[i] > '9' || (weight[0] == '1' && weight[i] != '0'))
                return false;
            positive |= weight[i] != '0';
        }
        return positive;
    }

    inline Encoding acceptEncoding(const char* header)
    {
        if (!header)
            return {true, true};
        enum class Preference { Unspecified, Allowed, Excluded };
        auto gzip = Preference::Unspecified;
        auto identity = Preference::Unspecified;
        auto wildcard = Preference::Unspecified;
        std::string_view remaining(header);
        while (!remaining.empty())
        {
            const auto comma = remaining.find(',');
            const auto entry = remaining.substr(0, comma);
            const auto semicolon = entry.find(';');
            const auto token = trim(entry.substr(0, semicolon));
            auto* preference = equalsToken(token, "gzip") ? &gzip :
                equalsToken(token, "identity") ? &identity : token == "*" ? &wildcard : nullptr;
            // Honor an exclusion even if the same coding appears more than once.
            if (preference && *preference != Preference::Excluded)
                *preference = semicolon == entry.npos || positiveWeight(entry.substr(semicolon + 1))
                    ? Preference::Allowed : Preference::Excluded;
            if (comma == remaining.npos)
                break;
            remaining.remove_prefix(comma + 1);
        }
        return {gzip == Preference::Allowed ||
                    (gzip == Preference::Unspecified && wildcard == Preference::Allowed),
                identity == Preference::Allowed ||
                    (identity == Preference::Unspecified && wildcard != Preference::Excluded)};
    }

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
