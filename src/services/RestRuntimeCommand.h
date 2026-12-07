#pragma once

#include <ArduinoJson.h>
#include "RestRequestPath.h"
#include "../config/SettingsTransaction.h"
#include <cstring>

namespace RestRuntimeCommand
{
    enum class Route { None, Navigation, Restart, FactoryReset };
    constexpr const char* Paths[] = {
        "/api/v1/display/navigation", "/api/v1/system/restart", "/api/v1/system/factory-reset"
    };

    inline Route route(const char* uri)
    {
        for (unsigned i = 0; i < sizeof(Paths) / sizeof(*Paths); ++i)
            if (RestRequestPath::matches(uri, Paths[i]))
                return static_cast<Route>(i + 1);
        return Route::None;
    }

    inline bool valid(Route command, JsonObjectConst body)
    {
        if (command == Route::None || body.size() != 1)
            return false;
        const bool navigation = command == Route::Navigation;
        const auto value = body[navigation ? "action" : "confirm"].as<JsonString>();
        const char* expected = navigation ? "next" : command == Route::Restart ? "restart" : "factory-reset";
        const auto size = std::strlen(expected);
        return value.size() == size && std::memcmp(value.c_str(), expected, size) == 0;
    }
}
