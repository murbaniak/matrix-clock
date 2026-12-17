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
    TemperatureUnit, PressureUnit, TemperatureEnabled,
    GlobalForegroundEnabled, GlobalForegroundColor, GlobalForegroundBrightness,
    GlobalBackgroundEnabled, GlobalBackgroundType, GlobalBackgroundColor, GlobalBackgroundBrightness,
    ClockForegroundGlobal, DateForegroundGlobal, IndoorForegroundGlobal, OutdoorForegroundGlobal, TextForegroundGlobal,
    HumidityForegroundGlobal, PressureForegroundGlobal, CopyrightForegroundGlobal,
    ClockBackgroundGlobal, DateBackgroundGlobal, IndoorBackgroundGlobal, OutdoorBackgroundGlobal, TextBackgroundGlobal,
    HumidityBackgroundGlobal, PressureBackgroundGlobal, CopyrightBackgroundGlobal,
    BackgroundMenuFirst
};

enum class SystemOperation : uint8_t { None, Restart, FactoryReset };

struct ChoiceValue
{
    uint8_t code = 0;
    bool operator==(const ChoiceValue& other) const { return code == other.code; }
    bool operator!=(const ChoiceValue& other) const { return !(*this == other); }
};

using SettingValue = std::variant<bool, ChoiceValue, uint32_t>;

inline constexpr MatrixColor MenuAppearanceColors[] = {
    MatrixColors::Black, MatrixColors::White, MatrixColors::Red, MatrixColors::Green,
    MatrixColors::Blue, MatrixColors::Yellow, MatrixColors::Cyan, MatrixColors::Magenta, MatrixColors::Orange
};
inline constexpr uint8_t CustomAppearanceColor = sizeof(MenuAppearanceColors) / sizeof(MenuAppearanceColors[0]);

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

    AppearancePaint foreground;
    AppearancePaint background{MatrixColors::Black, 0};
    // The master flag follows the per-view flags in each mask.
    static_assert(NormalViewCount < 16);
    static constexpr uint16_t MasterAppearanceBit = uint16_t{1} << NormalViewCount;
    uint16_t foregroundFlags = 0;
    uint16_t backgroundFlags = 0;
    bool foregroundOverride() const { return foregroundFlags & MasterAppearanceBit; }
    bool backgroundOverride() const { return backgroundFlags & MasterAppearanceBit; }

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
    uint8_t appendedViews = 0;
    uint8_t manualBrightnessPercent = 0; // Nonzero only for a REST brightness change.
};
