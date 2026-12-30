#pragma once

#include <ArduinoJson.h>
#include "RestRequestPath.h"
#include "../display/DisplayEngine.h"
#include <cstring>

namespace RestRuntimeCommand
{
    enum class Route { None, Navigation, Restart, FactoryReset, DisplayTest };
    constexpr const char* Paths[] = {
        "/api/v1/display/navigation", "/api/v1/system/restart", "/api/v1/system/factory-reset",
        "/api/v1/display/test"
    };

    inline Route route(const char* uri)
    {
        for (unsigned i = 0; i < sizeof(Paths) / sizeof(*Paths); ++i)
            if (RestRequestPath::matches(uri, Paths[i]))
                return static_cast<Route>(i + 1);
        return Route::None;
    }

    inline bool matches(JsonString value, const char* token)
    {
        const auto size = std::strlen(token);
        return value.size() == size && std::memcmp(value.c_str(), token, size) == 0;
    }

    inline constexpr const char* LedMatrixTestTokens[] = {
        nullptr, "full", "red", "green", "blue", "white", "checkerboard", "inverseCheckerboard",
        "horizontalBar", "verticalBar", "serpentineChase", "brightnessRamp", "off"
    };
    static_assert(sizeof(LedMatrixTestTokens) / sizeof(*LedMatrixTestTokens) ==
                  static_cast<unsigned>(LedMatrixTestPattern::Off) + 1);

    inline const char* ledMatrixTestToken(LedMatrixTestPattern pattern)
    {
        return LedMatrixTestTokens[static_cast<unsigned>(pattern)];
    }

    inline bool parseDisplayTest(JsonObjectConst body, size_t members, LedMatrixTestPattern& selection)
    {
        if (members != body.size())
            return false;
        const auto action = body["action"].as<JsonString>();
        if (members == 1 && matches(action, "stop"))
        {
            selection = LedMatrixTestPattern::None;
            return true;
        }
        if (members != 2 || !matches(action, "start"))
            return false;

        const auto pattern = body["pattern"].as<JsonString>();
        for (auto i = static_cast<unsigned>(LedMatrixTestPattern::Full);
             i <= static_cast<unsigned>(LedMatrixTestPattern::Off); ++i)
        {
            if (matches(pattern, LedMatrixTestTokens[i]))
            {
                selection = static_cast<LedMatrixTestPattern>(i);
                return true;
            }
        }
        return false;
    }

    inline bool valid(Route command, JsonObjectConst body)
    {
        if (command == Route::None || body.size() != 1)
            return false;
        const bool navigation = command == Route::Navigation;
        if (navigation && body["enabled"].is<bool>())
            return true;
        const auto value = body[navigation ? "action" : "confirm"].as<JsonString>();
        const char* expected = navigation ? "next" : command == Route::Restart ? "restart" : "factory-reset";
        return matches(value, expected);
    }
}
