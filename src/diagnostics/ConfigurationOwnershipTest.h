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
            !manager->getOwnedSnapshot(*snapshot))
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
            !manager->getOwnedSnapshot(*snapshot) || snapshot->revision.revision != original.revision + 1 ||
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
            !manager->getOwnedSnapshot(*snapshot) || snapshot->revision.revision != beforeSave ||
            snapshot->persistence != ConfigurationPersistence::Saved ||
            snapshot->config.display.views.time.use24HourFormat || !snapshot->restartRequired)
            return false;

        const auto beforeBrightness = snapshot->revision;
        return manager->commitBrightness({80, 0}, registry) == Result::Success &&
               manager->applyEdit(edit, beforeBrightness, 5300, registry, appended) == Result::RevisionConflict &&
               manager->brightnessConfig().manualPercent == 80;
    }
}
