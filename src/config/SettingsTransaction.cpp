#include "SettingsTransaction.h"

EditableSettings EditableSettings::from(const ApplicationConfig& config)
{
    const auto& presence = config.sensors.presence;
    const auto& ambient = config.sensors.ambientLight;
    EditableSettings result{config.display.brightness.mode, config.display.manualViewTimeoutMs,
            config.display.views.time.blinkColon, config.display.use24HourFormat, config.display.dateFormat,
            config.display.views.modes(), presence.enabled, presence.inactivityTimeoutMs,
            presence.inactiveMode, presence.dimBrightnessPercent, ambient.enabled, ambient.staleTimeoutMs,
            config.display.temperatureUnit, config.sensors.temperature.enabled,
            config.display.pressureUnit, config.sensors.temperature.staleTimeoutMs};
    result.foreground = config.display.appearance.foreground;
    result.background = config.display.appearance.solid;
    if (config.display.appearance.foregroundEnabled) result.foregroundFlags |= MasterAppearanceBit;
    if (config.display.appearance.backgroundEnabled) result.backgroundFlags |= MasterAppearanceBit;
    const auto views = config.display.views.appearances();
    for (size_t i = 0; i < views.size(); ++i)
    {
        if (views[i]->globalForeground) result.foregroundFlags |= uint16_t{1} << i;
        if (views[i]->globalBackground) result.backgroundFlags |= uint16_t{1} << i;
    }
    return result;
}

namespace
{
    ChoiceValue colorChoice(MatrixColor color)
    {
        for (uint8_t i = 0; i < CustomAppearanceColor; ++i)
            if (MenuAppearanceColors[i] == color)
                return {i};
        return {CustomAppearanceColor};
    }

    void setAppearanceFlag(uint16_t& flags, uint16_t bit, bool enabled)
    {
        if (enabled) flags |= bit;
        else flags &= ~bit;
    }

    size_t propertyIndex(SettingProperty property, SettingProperty first)
    {
        return static_cast<size_t>(property) - static_cast<size_t>(first);
    }
}

SettingValue EditableSettings::get(SettingProperty property) const
{
    const auto fg = propertyIndex(property, SettingProperty::ClockForegroundGlobal);
    const auto bg = propertyIndex(property, SettingProperty::ClockBackgroundGlobal);
    if (fg < NormalViewCount) return bool(foregroundFlags & (uint16_t{1} << fg));
    if (bg < NormalViewCount) return bool(backgroundFlags & (uint16_t{1} << bg));
    switch (property)
    {
        case SettingProperty::GlobalForegroundEnabled: return foregroundOverride();
        case SettingProperty::GlobalBackgroundEnabled: return backgroundOverride();
        case SettingProperty::GlobalForegroundColor: return colorChoice(foreground.color);
        case SettingProperty::GlobalBackgroundColor: return colorChoice(background.color);
        case SettingProperty::GlobalForegroundBrightness: return uint32_t{foreground.brightness};
        case SettingProperty::GlobalBackgroundBrightness: return uint32_t{background.brightness};
        case SettingProperty::GlobalBackgroundType: return ChoiceValue{static_cast<uint8_t>(BackgroundType::Solid)};
        case SettingProperty::BrightnessMode: return ChoiceValue{static_cast<uint8_t>(brightnessMode)};
        case SettingProperty::ManualViewTimeout: return manualViewTimeoutMs;
        case SettingProperty::BlinkColon: return blinkColon;
        case SettingProperty::TimeFormat: return ChoiceValue{static_cast<uint8_t>(use24HourFormat)};
        case SettingProperty::PresenceEnabled: return presenceEnabled;
        case SettingProperty::PresenceInactivityTimeout: return presenceInactivityTimeoutMs;
        case SettingProperty::PresenceInactiveMode: return ChoiceValue{static_cast<uint8_t>(presenceInactiveMode)};
        case SettingProperty::PresenceDimBrightness: return uint32_t{presenceDimBrightnessPercent};
        case SettingProperty::AmbientLightEnabled: return ambientLightEnabled;
        case SettingProperty::TemperatureUnit: return ChoiceValue{static_cast<uint8_t>(temperatureUnit)};
        case SettingProperty::PressureUnit: return ChoiceValue{static_cast<uint8_t>(pressureUnit)};
        case SettingProperty::TemperatureEnabled: return temperatureEnabled;
        default:
        {
            const auto bit = static_cast<unsigned>(property) - static_cast<unsigned>(SettingProperty::ClockMode);
            if (bit < NormalViewCount)
                return ChoiceValue{static_cast<uint8_t>(viewModes[bit])};
        }
    }
    return {};
}

bool EditableSettings::set(SettingProperty property, const SettingValue& value)
{
    const auto fg = propertyIndex(property, SettingProperty::ClockForegroundGlobal);
    const auto bg = propertyIndex(property, SettingProperty::ClockBackgroundGlobal);
    if (fg < NormalViewCount || bg < NormalViewCount)
    {
        const bool foregroundLayer = fg < NormalViewCount;
        const auto* enabled = std::get_if<bool>(&value);
        if (!enabled || (foregroundLayer ? foregroundOverride() : backgroundOverride()))
            return false;
        const auto bit = static_cast<uint16_t>(uint16_t{1} << (foregroundLayer ? fg : bg));
        setAppearanceFlag(foregroundLayer ? foregroundFlags : backgroundFlags, bit, *enabled);
        return true;
    }
    switch (property)
    {
        case SettingProperty::GlobalForegroundEnabled:
        case SettingProperty::GlobalBackgroundEnabled:
            if (const auto* enabled = std::get_if<bool>(&value))
            {
                setAppearanceFlag(property == SettingProperty::GlobalForegroundEnabled
                    ? foregroundFlags : backgroundFlags, MasterAppearanceBit, *enabled);
                return true;
            }
            break;
        case SettingProperty::GlobalForegroundColor:
        case SettingProperty::GlobalBackgroundColor:
            if (const auto* choice = std::get_if<ChoiceValue>(&value); choice && choice->code <= CustomAppearanceColor)
            {
                if (choice->code < CustomAppearanceColor)
                    (property == SettingProperty::GlobalForegroundColor ? foreground.color
                        : background.color) = MenuAppearanceColors[choice->code];
                return true;
            }
            break;
        case SettingProperty::GlobalForegroundBrightness:
        case SettingProperty::GlobalBackgroundBrightness:
            if (const auto* level = std::get_if<uint32_t>(&value); level && *level <= UINT8_MAX)
            {
                (property == SettingProperty::GlobalForegroundBrightness ? foreground.brightness
                    : background.brightness) = static_cast<uint8_t>(*level);
                return true;
            }
            break;
        case SettingProperty::GlobalBackgroundType:
            if (const auto* choice = std::get_if<ChoiceValue>(&value); choice && choice->code == 0)
                return true;
            break;
        case SettingProperty::BrightnessMode:
            if (const auto* choice = std::get_if<ChoiceValue>(&value))
            {
                if (choice->code <= static_cast<uint8_t>(BrightnessMode::Automatic))
                {
                    brightnessMode = static_cast<BrightnessMode>(choice->code);
                    return true;
                }
            }
            break;
        case SettingProperty::ManualViewTimeout:
            if (const auto* timeout = std::get_if<uint32_t>(&value))
            {
                if (*timeout)
                {
                    manualViewTimeoutMs = *timeout;
                    return true;
                }
            }
            break;
        case SettingProperty::TimeFormat:
            if (const auto* format = std::get_if<ChoiceValue>(&value); format && format->code <= 1)
            {
                use24HourFormat = format->code;
                return true;
            }
            break;
        case SettingProperty::TemperatureUnit:
            if (const auto* unit = std::get_if<ChoiceValue>(&value);
                unit && unit->code <= static_cast<uint8_t>(TemperatureUnit::Fahrenheit))
            {
                temperatureUnit = static_cast<TemperatureUnit>(unit->code);
                return true;
            }
            break;
        case SettingProperty::PressureUnit:
            if (const auto* unit = std::get_if<ChoiceValue>(&value);
                unit && unit->code <= static_cast<uint8_t>(PressureUnit::InHg))
            {
                pressureUnit = static_cast<PressureUnit>(unit->code);
                return true;
            }
            break;
        case SettingProperty::TemperatureEnabled:
            if (const auto* enabled = std::get_if<bool>(&value))
            {
                temperatureEnabled = *enabled;
                return true;
            }
            break;
        case SettingProperty::BlinkColon:
        case SettingProperty::PresenceEnabled:
        case SettingProperty::AmbientLightEnabled:
            if (const auto* enabled = std::get_if<bool>(&value))
            {
                auto& destination = property == SettingProperty::BlinkColon ? blinkColon :
                    property == SettingProperty::PresenceEnabled ? presenceEnabled : ambientLightEnabled;
                destination = *enabled;
                return true;
            }
            break;
        case SettingProperty::PresenceInactivityTimeout:
            if (const auto* timeout = std::get_if<uint32_t>(&value))
            {
                presenceInactivityTimeoutMs = *timeout;
                return true;
            }
            break;
        case SettingProperty::PresenceInactiveMode:
            if (const auto* mode = std::get_if<ChoiceValue>(&value);
                mode && mode->code <= static_cast<uint8_t>(PresenceInactiveMode::Off))
            {
                presenceInactiveMode = static_cast<PresenceInactiveMode>(mode->code);
                return true;
            }
            break;
        case SettingProperty::PresenceDimBrightness:
            if (const auto* percent = std::get_if<uint32_t>(&value); percent && *percent <= UINT8_MAX)
            {
                presenceDimBrightnessPercent = static_cast<uint8_t>(*percent);
                return true;
            }
            break;
        default:
        {
            const auto bit = static_cast<unsigned>(property) - static_cast<unsigned>(SettingProperty::ClockMode);
            if (const auto* choice = std::get_if<ChoiceValue>(&value);
                choice && bit < NormalViewCount && validViewMode(static_cast<ViewMode>(choice->code)))
            {
                viewModes[bit] = static_cast<ViewMode>(choice->code);
                return true;
            }
            break;
        }
    }
    return false;
}

void EditableSettings::apply(ApplicationConfig& config) const
{
    config.display.brightness.mode = brightnessMode;
    config.display.manualViewTimeoutMs = manualViewTimeoutMs;
    config.display.views.time.blinkColon = blinkColon;
    config.display.use24HourFormat = use24HourFormat;
    config.display.dateFormat = dateFormat;
    config.display.views.setModes(viewModes);
    config.display.appearance.foreground = foreground;
    config.display.appearance.solid = background;
    config.display.appearance.foregroundEnabled = foregroundOverride();
    config.display.appearance.backgroundEnabled = backgroundOverride();
    const auto views = config.display.views.appearances();
    for (size_t i = 0; i < views.size(); ++i)
    {
        views[i]->globalForeground = foregroundFlags & (uint16_t{1} << i);
        views[i]->globalBackground = backgroundFlags & (uint16_t{1} << i);
    }
    auto& presence = config.sensors.presence;
    presence.enabled = presenceEnabled;
    presence.inactivityTimeoutMs = presenceInactivityTimeoutMs;
    presence.inactiveMode = presenceInactiveMode;
    presence.dimBrightnessPercent = presenceDimBrightnessPercent;
    config.sensors.ambientLight.enabled = ambientLightEnabled;
    config.display.pressureUnit = pressureUnit;
    config.display.temperatureUnit = temperatureUnit;
    config.sensors.temperature.enabled = temperatureEnabled;
}

bool EditableSettings::operator==(const EditableSettings& other) const
{
    return brightnessMode == other.brightnessMode &&
           manualViewTimeoutMs == other.manualViewTimeoutMs && blinkColon == other.blinkColon &&
           use24HourFormat == other.use24HourFormat && dateFormat == other.dateFormat && viewModes == other.viewModes &&
           presenceEnabled == other.presenceEnabled && presenceInactivityTimeoutMs == other.presenceInactivityTimeoutMs &&
           presenceInactiveMode == other.presenceInactiveMode && presenceDimBrightnessPercent == other.presenceDimBrightnessPercent &&
           ambientLightEnabled == other.ambientLightEnabled &&
           pressureUnit == other.pressureUnit && temperatureUnit == other.temperatureUnit && temperatureEnabled == other.temperatureEnabled &&
           foreground == other.foreground && background == other.background &&
           foregroundFlags == other.foregroundFlags && backgroundFlags == other.backgroundFlags;
}
