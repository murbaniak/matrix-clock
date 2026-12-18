#pragma once

#include <cstdint>
#include <variant>
#include "ApplicationConfig.h"
#include "ConfigurationUpdateResult.h"

enum class SettingProperty : uint8_t
{
    BrightnessMode, ManualViewTimeout, BlinkColon, TimeFormat,
    ClockMode, DateMode, IndoorMode, OutdoorMode, TextMode, HumidityMode, PressureMode, CopyrightMode,
    PresenceEnabled, PresenceInactivityTimeout, PresenceInactiveMode, PresenceDimBrightness, AmbientLightEnabled,
    TemperatureUnit, PressureUnit, TemperatureEnabled
};

enum class SystemOperation : uint8_t { None, Restart, FactoryReset };
enum class SettingsProducer : uint8_t { Editor, Aux };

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
    DateFormat dateFormat = DateFormat::DayMonth;
    ViewModes viewModes{};
    bool presenceEnabled = true;
    uint32_t presenceInactivityTimeoutMs = PresenceConfig::DefaultInactivityTimeoutMs;
    PresenceInactiveMode presenceInactiveMode = PresenceInactiveMode::Dimmed;
    uint8_t presenceDimBrightnessPercent = 10;
    bool ambientLightEnabled = true;
    uint32_t ambientLightStaleTimeoutMs = AmbientLightConfig{}.staleTimeoutMs;

    TemperatureUnit temperatureUnit = TemperatureUnit::Celsius;
    bool temperatureEnabled = true;
    PressureUnit pressureUnit = PressureUnit::HPa;
    uint32_t temperatureStaleTimeoutMs = TemperatureSensorConfig{}.staleTimeoutMs;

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
    SettingsProducer producer = SettingsProducer::Editor;
};

struct SettingsResult
{
    uint32_t id = 0;
    EditableSettings values;
    ConfigurationUpdateResult status = ConfigurationUpdateResult::Success;
    uint8_t appendedView = NormalViewCount;
    uint8_t appendedViews = 0;
    uint8_t manualBrightnessPercent = 0; // Nonzero only for a REST brightness change.
    SettingsProducer producer = SettingsProducer::Editor;
};

static_assert(sizeof(SettingsResult) <= 64, "SettingsResult exceeds the event payload capacity");
