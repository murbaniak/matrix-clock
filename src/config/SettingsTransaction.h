#pragma once

#include <cstdint>
#include <variant>
#include "ApplicationConfig.h"
#include "ConfigurationUpdateResult.h"

enum class SettingProperty : uint8_t
{
    BrightnessMode, ManualViewTimeout, BlinkColon, TimeFormat,
    ClockMode, DateMode, IndoorMode, OutdoorMode, ScrollingMode
};

enum class SystemOperation : uint8_t { None, Restart, FactoryReset };

struct ChoiceValue
{
    uint8_t code = 0;
    bool operator==(const ChoiceValue& other) const { return code == other.code; }
    bool operator!=(const ChoiceValue& other) const { return !(*this == other); }
};

using SettingValue = std::variant<bool, ChoiceValue, uint32_t>;

struct EditableSettings
{
    BrightnessMode brightnessMode = BrightnessMode::Automatic;
    uint32_t manualViewTimeoutMs = 5000;
    bool blinkColon = true;
    bool use24HourFormat = true;
    ViewModes viewModes{};

    static EditableSettings from(const ApplicationConfig& config);
    SettingValue get(SettingProperty property) const;
    bool set(SettingProperty property, const SettingValue& value);
    void apply(ApplicationConfig& config) const;
    bool operator==(const EditableSettings& other) const;
};

struct SettingChange
{
    SettingProperty property = SettingProperty::BrightnessMode;
    SettingValue original{};
    SettingValue proposed{};
};

struct SettingsRequest
{
    uint32_t id = 0;
    SettingChange change;
    SystemOperation operation = SystemOperation::None;
};

struct SettingsResult
{
    uint32_t id = 0;
    ConfigurationUpdateResult status = ConfigurationUpdateResult::Success;
    EditableSettings values;
    uint8_t appendedView = NormalViewCount;
};
