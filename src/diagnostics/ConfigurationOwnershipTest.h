#pragma once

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
            manager->locationResolutionRequest().timeoutMs == 11000 ||
            !snapshot->restartRequired || snapshot->runtime != ConfigurationRuntime::PendingHandoff ||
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
            snapshot->config.display.views.time.use24HourFormat || !snapshot->restartRequired)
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
            R"({"display":{"views":{"time":{"appearance":{}}}}})",
            R"({"device":{"location":{}}})",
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
            snapshot->restartRequired &&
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
        constexpr const char* original = R"({"display":{"brightness":{"mode":"automatic","manualPercent":100},"views":{"scrolling":{"text":"MATRIX CLOCK","appearance":{"foregroundColor":"lime"}}}},"services":{"dateTime":{"ntpServers":["ch.pool.ntp.org","pool.ntp.org","time.google.com"]}}})";
        return apply(original, 0) &&
            apply(R"({"display":{"brightness":{"mode":"manual","manualPercent":40}}})", 1) &&
            apply(R"({"display":{"brightness":{"manualPercent":80}}})", 1) &&
            snapshot->config.display.brightness.mode == BrightnessMode::Manual &&
            snapshot->config.display.brightness.manualPercent == 80 &&
            apply(R"({"display":{"views":{"scrolling":{"text":"REST API TEST","appearance":{"foregroundColor":"red"}}}}})", 1) &&
            snapshot->restartRequired &&
            std::strcmp(snapshot->config.display.views.scrolling.text, "REST API TEST") == 0 &&
            snapshot->config.display.views.scrolling.appearance.foregroundColor == MatrixColor(255, 0, 0) &&
            apply(R"({"services":{"dateTime":{"ntpServers":["pool.ntp.org","time.google.com"]}}})", 1) &&
            !snapshot->config.services.dateTime.ntpServers[2][0] &&
            apply(original, 1) && apply(original, 0) && !snapshot->restartRequired;
    }

}
