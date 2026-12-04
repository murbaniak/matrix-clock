#include "SettingsTransaction.h"

EditableSettings EditableSettings::from(const ApplicationConfig& config)
{
    return {config.display.brightness.mode, config.display.manualViewTimeoutMs,
            config.display.views.time.blinkColon, config.display.views.time.use24HourFormat,
            config.display.views.modes()};
}

SettingValue EditableSettings::get(SettingProperty property) const
{
    switch (property)
    {
        case SettingProperty::BrightnessMode: return ChoiceValue{static_cast<uint8_t>(brightnessMode)};
        case SettingProperty::ManualViewTimeout: return manualViewTimeoutMs;
        case SettingProperty::BlinkColon: return blinkColon;
        case SettingProperty::TimeFormat: return ChoiceValue{static_cast<uint8_t>(use24HourFormat)};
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
    switch (property)
    {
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
        case SettingProperty::BlinkColon:
            if (const auto* blink = std::get_if<bool>(&value))
            {
                blinkColon = *blink;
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
    config.display.views.time.use24HourFormat = use24HourFormat;
    config.display.views.setModes(viewModes);
}

bool EditableSettings::operator==(const EditableSettings& other) const
{
    return brightnessMode == other.brightnessMode &&
           manualViewTimeoutMs == other.manualViewTimeoutMs && blinkColon == other.blinkColon &&
           use24HourFormat == other.use24HourFormat && viewModes == other.viewModes;
}
