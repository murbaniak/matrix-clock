#pragma once

#include "../config/TemperatureForegroundMenu.h"

#include "../config/ConfigurationMailbox.h"
#include "../config/ConfigurationManager.h"

namespace ConfigurationOwnershipTest
{
    inline bool mailbox()
    {
        using Wait = ConfigurationMailbox::WaitResult;
        ConfigurationMailbox box;
        auto first = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
        auto next = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
        if (!first || !next)
            return false;
        ConfigurationMailbox::Request result;
        const auto canceled = box.submit(first);
        if (!canceled || first || box.submit(next) || !next ||
            box.collect(canceled, result, true) != Wait::Canceled || box.claim())
            return false;
        const auto claimed = box.submit(next);
        auto* owner = box.claim();
        if (!claimed || claimed == canceled || !owner ||
            box.collect(canceled, result) != Wait::Invalid ||
            box.collect(claimed, result) != Wait::Pending ||
            box.collect(claimed, result, true) != Wait::OutcomeUnknown)
            return false;
        auto later = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
        if (!later || box.submit(later))
            return false;
        owner->result = ConfigurationUpdateResult::Success;
        box.complete();
        if (box.collect(claimed, result) != Wait::Invalid)
            return false;
        const auto reset = box.submit(later);
        box.suspend();
        if (!reset || box.claim() || box.collect(reset, result) != Wait::Ready ||
            result->result != ConfigurationUpdateResult::ResetPending || box.submit(result))
            return false;
        box.resume();
        const auto recovered = box.submit(result);
        if (!recovered || !box.claim())
            return false;
        box.complete();
        return box.collect(claimed, result) == Wait::Invalid &&
               box.collect(recovered, result, true) == Wait::Ready && result;
    }

    inline bool transactions(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;
        manager->setBootId({1});
        if (!manager->begin(ConfigurationProfile::Production, registry, *errors) ||
            !manager->copySnapshot(*snapshot))
            return false;
        const auto original = snapshot->revision;
        ConfigurationEdit edit{EditableSettings::from(snapshot->config), snapshot->config.services};
        uint8_t appended = 0;
        auto priorBoot = original;
        priorBoot.boot[0] = 2;
        if (manager->applyEdit(edit, priorBoot, 0, registry, appended) != Result::RevisionConflict ||
            manager->applyEdit(edit, original, 0, registry, appended) != Result::Success ||
            manager->getRevision() != original.revision || manager->settingsSaveReady(10000))
            return false;

        edit.settings.temperatureUnit = TemperatureUnit::Fahrenheit;
        edit.settings.manualViewTimeoutMs = 0;
        if (manager->applyEdit(edit, original, 0, registry, appended) != Result::ValidationFailed ||
            manager->editableSettings().temperatureUnit != TemperatureUnit::Celsius ||
            manager->getRevision() != original.revision)
            return false;
        edit.settings.manualViewTimeoutMs = 7000;
        edit.services.weather.requestTimeoutMs = 11000;
        if (manager->applyEdit(edit, original, 100, registry, appended) != Result::Success ||
            !manager->copySnapshot(*snapshot) || snapshot->revision.revision != original.revision + 1 ||
            snapshot->config.display.temperatureUnit != TemperatureUnit::Fahrenheit ||
            snapshot->config.display.manualViewTimeoutMs != 7000 ||
            snapshot->config.services.weather.requestTimeoutMs != 11000 ||
            manager->locationResolutionRequest().timeoutMs != 11000 ||
            snapshot->restartRequired || snapshot->runtime != ConfigurationRuntime::PendingHandoff ||
            manager->settingsSaveReady(5099))
            return false;

        manager->runtimeHandedOff();
        const auto accepted = snapshot->revision;
        if (manager->applySetting({SettingProperty::TimeFormat, ChoiceValue{1}, ChoiceValue{0}}, 200, registry) !=
                Result::Success ||
            manager->applySetting({SettingProperty::TimeFormat, ChoiceValue{1}, ChoiceValue{0}}, 201, registry) !=
                Result::RevisionConflict ||
            manager->applyEdit(edit, accepted, 202, registry, appended) != Result::RevisionConflict ||
            manager->settingsSaveReady(5199))
            return false;
        const auto beforeSave = manager->getRevision();
        if (manager->persistSettings(5200, registry, {}) != Result::Success ||
            !manager->copySnapshot(*snapshot) || snapshot->revision.revision != beforeSave ||
            snapshot->persistence != ConfigurationPersistence::Saved ||
            snapshot->config.display.use24HourFormat || snapshot->restartRequired)
            return false;

        const auto beforeBrightness = snapshot->revision;
        return manager->commitBrightness({80, 0}, registry) == Result::Success &&
               manager->applyEdit(edit, beforeBrightness, 5300, registry, appended) == Result::RevisionConflict &&
               manager->brightnessConfig().manualPercent == 80;
    }

    inline bool mergePatch(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;

        manager->setBootId({1});
        if (!manager->begin(ConfigurationProfile::Production, registry, *errors) ||
            !manager->copySnapshot(*snapshot))
            return false;

        uint8_t appended = 0;
        const auto apply = [&](const char* json, ConfigurationRevision revision, uint64_t time)
        {
            JsonDocument patch;
            if (deserializeJson(patch, json))
                return Result::ValidationFailed;
            return manager->applyMergePatch(patch, revision, time, registry, appended);
        };
        const auto initial = snapshot->revision;
        auto priorBoot = initial;
        priorBoot.boot[0] = 2;
        if (apply("{}", priorBoot, 0) != Result::RevisionConflict ||
            apply("{}", initial, 0) != Result::Success)
            return false;

        const char* invalid[] = {
            R"({"display":{"temperatureUnit":null}})",
            R"({"display":{"temperatureUnit":"fahrenheit","manualViewTimeoutMs":0}})",
            R"({"display":{"temperatureUnit":false}})",
            R"({"display":{"views":{"time":{"appearance":{"scrollSpeed":0}}}}})",
            R"({"device":{"location":{"latitude":0}}})",
            R"({"services":{"wifi":{"enabled":false}}})",
            R"({"services":{"wifi":{"password":"redacted"}}})",
            R"({"services":{"dateTime":{"ntpServers":[]}}})"
        };
        for (const auto* json : invalid)
            if (apply(json, initial, 10) != Result::ValidationFailed ||
                manager->getRevision() != initial.revision)
                return false;

        if (apply(R"({"display":{"temperatureUnit":"fahrenheit","views":{"time":{"blinkColon":false}}},"services":{"dateTime":{"ntpServers":["a.example","b.example","c.example"]}}})",
                  initial, 100) != Result::Success)
            return false;

        return manager->copySnapshot(*snapshot) && snapshot->revision.revision == initial.revision + 1 &&
            snapshot->config.display.temperatureUnit == TemperatureUnit::Fahrenheit &&
            !snapshot->config.display.views.time.blinkColon &&
            std::strcmp(snapshot->config.services.dateTime.ntpServers[2], "c.example") == 0 &&
            !snapshot->restartRequired &&
            apply("{}", initial, 200) == Result::RevisionConflict &&
            apply("{}", snapshot->revision, 200) == Result::Success &&
            !manager->settingsSaveReady(5099) && manager->settingsSaveReady(5100) &&
            manager->getRevision() == snapshot->revision.revision;
    }


    inline bool nestedWokwiPatches(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;
        manager->setBootId({3});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors))
            return false;
        const auto apply = [&](const char* json, uint32_t expectedDelta)
        {
            if (!manager->copySnapshot(*snapshot))
                return false;
            const auto revision = snapshot->revision;
            JsonDocument patch;
            uint8_t appended = 0;
            return !deserializeJson(patch, json) &&
                manager->applyMergePatch(patch, revision, 100, registry, appended) == Result::Success &&
                manager->copySnapshot(*snapshot) &&
                snapshot->revision.revision == revision.revision + expectedDelta;
        };
        constexpr const char* original = R"({"display":{"brightness":{"mode":"automatic","manualPercent":100},"views":{"text":{"text":"MATRIX CLOCK","appearance":{"foreground":{"color":"lime"}}}}},"services":{"dateTime":{"ntpServers":["ch.pool.ntp.org","pool.ntp.org","time.google.com"]}}})";
        return apply(original, 0) &&
            apply(R"({"display":{"brightness":{"mode":"manual","manualPercent":40}}})", 1) &&
            apply(R"({"display":{"brightness":{"manualPercent":80}}})", 1) &&
            snapshot->config.display.brightness.mode == BrightnessMode::Manual &&
            snapshot->config.display.brightness.manualPercent == 80 &&
            apply(R"({"display":{"views":{"text":{"text":"REST API TEST","appearance":{"foreground":{"color":"red"}}}}}})", 1) &&
            !snapshot->restartRequired &&
            std::strcmp(snapshot->config.display.views.text.text, "REST API TEST") == 0 &&
            snapshot->config.display.views.text.appearance.foregroundColor == MatrixColor(255, 0, 0) &&
            apply(R"({"display":{"views":{"text":{"text":""}}}})", 1) &&
            snapshot->config.display.views.text.text[0] == '\0' &&
            apply(R"({"display":{"views":{"text":{"appearance":{"foreground":{"color":"blue"}}}}}})", 1) &&
            snapshot->config.display.views.text.text[0] == '\0' &&
            apply(R"({"services":{"dateTime":{"ntpServers":["pool.ntp.org","time.google.com"]}}})", 1) &&
            !snapshot->restartRequired && !snapshot->config.services.dateTime.ntpServers[2][0] &&
            apply(original, 1) && apply(original, 0) &&
            std::strcmp(snapshot->config.display.views.text.text, "MATRIX CLOCK") == 0 &&
            !snapshot->restartRequired;
    }

    inline bool editorPatches(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;
        manager->setBootId({4});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors) ||
            !manager->copySnapshot(*snapshot))
            return false;
        const auto initial = snapshot->revision;
        const auto location = manager->locationResolutionRequest();
        uint8_t appended = 0;
        const auto apply = [&](const char* json, ConfigurationRevision revision, uint64_t now)
        {
            JsonDocument patch;
            if (deserializeJson(patch, json))
                return Result::NotInitialized;
            return manager->applyMergePatch(patch, revision, now, registry, appended);
        };

        const char* invalid[] = {
            R"({"display":{"sequence":[]}})",
            R"({"display":{"views":{"scrolling":{"text":"LEGACY"}}}})",
            R"({"display":{"sequence":[{"id":"time","durationMs":1},{"id":"date","durationMs":1},{"id":"indoor","durationMs":1},{"id":"outdoor","durationMs":1},{"id":"scrolling","durationMs":1}]}})",
            R"({"display":{"sequence":[{"id":"settings","durationMs":10}]}})",
            R"({"display":{"sequence":[{"id":"time","durationMs":-1}]}})",
            R"({"display":{"sequence":[{"id":"time","durationMs":4294967296}]}})",
            R"({"display":{"sequence":[{"id":"time","durationMs":0},{"id":"date","durationMs":1},{"id":"indoor","durationMs":1},{"id":"outdoor","durationMs":1}]}})",
            R"({"display":{"sequence":[{"id":"time","durationMs":10,"enabled":true}]}})",
            R"({"display":{"brightness":{"curve":[{"lux":0,"brightnessPercent":1}]}}})",
            R"({"display":{"brightness":{"curve":[{"lux":10,"brightnessPercent":1},{"lux":10,"brightnessPercent":5}]}}})",
            R"({"display":{"brightness":{"curve":[{"lux":0,"brightnessPercent":50},{"lux":10,"brightnessPercent":5}]}}})",
            R"({"display":{"brightness":{"curve":[{"lux":0,"brightnessPercent":1},{"lux":10,"brightnessPercent":101}]}}})",
            R"({"display":{"temperatureUnit":"fahrenheit"},"device":{"location":{"name":"forged"}}})",
            R"({"device":{"location":{"resolved":true}}})",
            R"({"device":{"name":"other"}})",
            R"({"device":{"location":{"countryCode":"XX"}}})",
            R"({"schemaVersion":17})",
            R"({"device":{"location":{"postalCode":"8001"}}})",
            R"({"display":{"views":{"time":{"use24HourFormat":false}}}})",
            R"({"display":{"views":{"date":{"format":"monthDay"}}}})",
            R"({"display":{"dateFormat":"invalid"},"device":{"location":{"searchTerm":"Gdynia"}}})"
        };
        for (const auto* json : invalid)
            if (apply(json, initial, 10) != Result::ValidationFailed || manager->getRevision() != initial.revision)
                return false;

        constexpr const char* curve = R"({"display":{"brightness":{"curve":[{"lux":0,"brightnessPercent":2},{"lux":500,"brightnessPercent":72}]}}})";
        if (apply(curve, initial, 50) != Result::Success || !manager->copySnapshot(*snapshot) ||
            snapshot->restartRequired || manager->brightnessConfig().curvePointCount != 2 ||
            manager->brightnessConfig().curve[1].brightnessPercent != 72)
            return false;

        constexpr const char* edit = R"({
            "display":{
                "sequence":[{"id":"date","durationMs":1},{"id":"time","durationMs":4294967295},{"id":"outdoor","durationMs":2},{"id":"time","durationMs":0},{"id":"indoor","durationMs":3}],
                "dateFormat":"monthDay","views":{"text":{"mode":"manual"},"date":{"appearance":{"foreground":{"color":"#12345678"},"background":{"solid":{"color":"#11223344","brightness":9}},"scrollSpeed":30,"scrollGapPixels":0}}},
                "overlays":{"brightness":{"durationMs":4000,"appearance":{"scrollEndDelayMs":10}},"settings":{"editingForegroundColor":"#01020304","appearance":{"scrollStartDelayMs":0}}}
            },
            "device":{"location":{"searchTerm":"8134"}},
            "services":{"dateTime":{"timezone":"UTC0","ntpServers":["pool.ntp.org"]},"weather":{"requestTimeoutMs":12000}}
        })";
        const auto afterCurve = snapshot->revision;
        if (apply(edit, afterCurve, 100) != Result::Success || appended || !manager->copySnapshot(*snapshot))
            return false;

        const auto& config = snapshot->config;
        const auto& display = config.display;
        const auto& sequence = display.sequence;
        const auto& request = manager->locationResolutionRequest();
        if (snapshot->revision.revision != initial.revision + 2 || snapshot->restartRequired ||
            sequence.entryCount != 5 || std::strcmp(sequence.entries[0].id, "date") ||
            std::strcmp(sequence.entries[3].id, "time") || sequence.entries[1].durationMs != UINT32_MAX ||
            sequence.entries[3].durationMs != 0 || display.dateFormat != DateFormat::MonthDay ||
            display.views.date.appearance.foregroundColor != MatrixColor(0x12, 0x34, 0x56, 0x78) ||
            display.views.date.appearance.backgroundColor != MatrixColor(0x11, 0x22, 0x33, 0x44) ||
            display.views.date.appearance.backgroundBrightness != 9 ||
            display.overlays.brightness.durationMs != 4000 ||
            display.overlays.settings.editingForegroundColor != MatrixColor(1, 2, 3, 4) ||
            display.temperatureUnit != TemperatureUnit::Celsius ||
            std::strcmp(config.services.dateTime.timezone, "UTC0") || config.services.dateTime.ntpServers[1][0] ||
            config.services.weather.requestTimeoutMs != 12000 ||
            std::strcmp(request.location.searchTerm, "8134") || request.location.resolved ||
            request.generation != location.generation + 1 || request.timeoutMs != 12000 ||
            manager->commitResolvedLocation(location.location, location.generation, registry) != Result::RevisionConflict)
            return false;

        const auto accepted = snapshot->revision;
        return apply(edit, afterCurve, 200) == Result::RevisionConflict &&
               apply(edit, accepted, 200) == Result::Success &&
               manager->getRevision() == accepted.revision &&
               !manager->settingsSaveReady(5099) && manager->settingsSaveReady(5100) &&
               manager->persistSettings(5100, registry, {}) == Result::Success &&
               manager->copySnapshot(*snapshot) && snapshot->revision.revision == accepted.revision &&
               snapshot->persistence == ConfigurationPersistence::Saved && !snapshot->restartRequired;
    }

    inline bool temperatureForeground(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;
        manager->setBootId({5});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors) || !manager->copySnapshot(*snapshot))
            return false;
        const auto apply = [&](const char* json) {
            JsonDocument patch;
            uint8_t appended = 0;
            if (deserializeJson(patch, json))
                return Result::ValidationFailed;
            return manager->applyMergePatch(patch, snapshot->revision, 100, registry, appended);
        };
        const auto original = snapshot->revision.revision;
        if (apply(R"({"display":{"views":{"indoor":{"foregroundMode":"temperature","temperatureGradient":[]}}}})") !=
                Result::ValidationFailed || manager->getRevision() != original)
            return false;
        if (apply(R"({"display":{"views":{"indoor":{"foregroundMode":"temperature"}}}})") != Result::Success ||
            !manager->copySnapshot(*snapshot) || !snapshot->config.display.views.indoor.foreground.temperatureDependent ||
            snapshot->config.display.views.outdoor.foreground.temperatureDependent)
            return false;

        const auto threshold = TemperatureForegroundMenu::property(0, 3);
        auto values = TemperatureForegroundMenu::read(snapshot->config.display, 0);
        if (manager->applySetting({threshold, values.get(3), uint32_t(1160)}, 200, registry) != Result::ValidationFailed ||
            manager->applySetting({threshold, values.get(3), uint32_t(1110)}, 200, registry) != Result::Success ||
            !manager->copySnapshot(*snapshot))
            return false;
        return snapshot->config.display.views.indoor.foreground.anchors[0].tenthsC == 110 &&
               snapshot->config.display.views.outdoor.foreground == TemperatureForeground::outdoor() &&
               manager->persistSettings(5200, registry, {}) == Result::Success;
    }

    inline bool displayHandoff(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto display = std::unique_ptr<DisplayConfig>(new (std::nothrow) DisplayConfig);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !display || !errors)
            return false;

        manager->setBootId({5});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors) ||
            !manager->copySnapshot(*snapshot))
            return false;
        const auto apply = [&](const char* text, uint64_t now)
        {
            JsonDocument patch;
            uint8_t appended = 0;
            return !deserializeJson(patch, text) &&
                manager->applyMergePatch(patch, snapshot->revision, now, registry, appended) == Result::Success &&
                manager->copySnapshot(*snapshot);
        };
        if (!apply(R"({"display":{"temperatureUnit":"fahrenheit","manualViewTimeoutMs":7000,"brightness":{"mode":"manual","manualPercent":65},"use24HourFormat":false,"dateFormat":"monthDay","views":{"time":{"blinkColon":false},"indoor":{"showIcon":false}},"overlays":{"brightness":{"durationMs":8500},"settings":{"inactivityTimeoutMs":9000}}}})", 100) ||
            snapshot->restartRequired || snapshot->persistence == ConfigurationPersistence::Saved)
            return false;
        if (!apply(R"({"display":{"overlays":{"brightness":{"durationMs":10000}},"views":{"text":{"text":"LIVE DISPLAY"}}}})", 200))
            return false;

        uint32_t revision = 0;
        return manager->copyDisplayConfig(*display, revision) && revision == snapshot->revision.revision &&
               display->manualViewTimeoutMs == 7000 && display->temperatureUnit == TemperatureUnit::Fahrenheit &&
               display->brightness.mode == BrightnessMode::Manual && display->brightness.manualPercent == 65 &&
               display->dateFormat == DateFormat::MonthDay && !display->use24HourFormat &&
               !display->views.time.blinkColon && !display->views.indoor.showIcon &&
               std::strcmp(display->views.text.text, "LIVE DISPLAY") == 0 &&
               display->overlays.settings.inactivityTimeoutMs == 9000 &&
               display->overlays.brightness.durationMs == 10000 &&
               !manager->copyDisplayConfig(*display, revision) && !manager->settingsSaveReady(5199) &&
               !snapshot->restartRequired &&
               apply(R"({"services":{"dateTime":{"timezone":"UTC0"}},"display":{"manualViewTimeoutMs":8000}})", 300) &&
               !snapshot->restartRequired;
    }

    inline bool dateTimeHandoff(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;

        manager->setBootId({6});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors) || !manager->copySnapshot(*snapshot))
            return false;

        const auto apply = [&](const char* text, uint64_t now)
        {
            JsonDocument patch;
            uint8_t appended = 0;
            return !deserializeJson(patch, text) &&
                manager->applyMergePatch(patch, snapshot->revision, now, registry, appended) == Result::Success &&
                manager->copySnapshot(*snapshot);
        };

        constexpr const char* latest =
            R"({"services":{"dateTime":{"timezone":"UTC-12","syncIntervalMs":15000,"ntpServers":["latest.example"]}}})";
        if (!apply(R"({"services":{"dateTime":{"syncIntervalMs":30000,"ntpServers":["old.example"]}}})", 100) ||
            snapshot->restartRequired || !apply(latest, 200) || snapshot->restartRequired ||
            !manager->settingsSaveReady(5200) || manager->settingsSaveReady(5199))
            return false;

        DateTimeConfig runtime;
        uint32_t revision = 0;
        return manager->copyDateTimeConfig(runtime, revision) && revision == snapshot->revision.revision &&
               std::strcmp(runtime.timezone, "UTC-12") == 0 && runtime.syncIntervalMs == 15000 &&
               std::strcmp(runtime.ntpServers[0], "latest.example") == 0 && !runtime.ntpServers[1][0] &&
               apply(latest, 300) && !manager->copyDateTimeConfig(runtime, revision) &&
               apply(R"({"services":{"dateTime":{"timezone":"UTC0"},"weather":{"requestTimeoutMs":12000}}})", 400) &&
               !snapshot->restartRequired && manager->copyDateTimeConfig(runtime, revision) &&
               std::strcmp(runtime.timezone, "UTC0") == 0 && runtime.syncIntervalMs == 15000;
    }

    inline bool weatherHandoff(const ViewRegistry& registry)
    {
        using Result = ConfigurationUpdateResult;
        auto manager = std::unique_ptr<ConfigurationManager>(new (std::nothrow) ConfigurationManager);
        auto snapshot = std::unique_ptr<ConfigurationSnapshot>(new (std::nothrow) ConfigurationSnapshot);
        auto errors = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult);
        if (!manager || !snapshot || !errors)
            return false;
        manager->setBootId({7});
        if (!manager->begin(ConfigurationProfile::Wokwi, registry, *errors) || !manager->copySnapshot(*snapshot))
            return false;
        const auto apply = [&](const char* text, uint64_t now)
        {
            JsonDocument patch;
            uint8_t appended = 0;
            return !deserializeJson(patch, text) &&
                manager->applyMergePatch(patch, snapshot->revision, now, registry, appended) == Result::Success &&
                manager->copySnapshot(*snapshot) && !snapshot->restartRequired;
        };
        const auto initialEpoch = manager->weatherEpoch();
        constexpr const char* latest = R"({"services":{"dateTime":{"timezone":"UTC0"},"weather":{"enabled":true,"requestTimeoutMs":12000}},"device":{"location":{"searchTerm":"8134"}},"display":{"manualViewTimeoutMs":8000},"sensors":{"ambientLight":{"enabled":false},"temperature":{"enabled":false},"presence":{"enabled":false}}})";
        if (!apply(R"({"services":{"weather":{"enabled":false}},"device":{"location":{"searchTerm":"8001"}}})", 100) ||
            !apply(latest, 200))
            return false;
        WeatherConfig weather;
        LocationResolutionRequest request;
        uint32_t epoch = 0, revision = 0;
        if (!manager->copyWeatherConfig(weather, request, epoch, revision) || epoch != initialEpoch + 2 ||
            !weather.enabled || weather.requestTimeoutMs != 12000 || request.timeoutMs != 12000 ||
            request.location.resolved || std::strcmp(request.location.searchTerm, "8134") ||
            manager->ambientLightConfig().enabled || manager->temperatureSensorConfig().enabled ||
            manager->presenceConfig().enabled || !apply(latest, 300) ||
            manager->copyWeatherConfig(weather, request, epoch, revision))
            return false;

        return apply(R"({"display":{"manualViewTimeoutMs":9000}})", 400) &&
               manager->copyWeatherConfig(weather, request, epoch, revision) &&
               epoch == initialEpoch + 2 && !manager->settingsSaveReady(5399);
    }

}
