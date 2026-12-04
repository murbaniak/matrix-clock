#include "SettingsTransaction.h"

EditableSettings EditableSettings::from(const ApplicationConfig& config)
{
    return {config.display.brightness.mode, config.display.manualViewTimeoutMs,
            config.display.views.time.blinkColon};
}

SettingValue EditableSettings::get(SettingProperty property) const
{
    switch (property)
    {
        case SettingProperty::BrightnessMode: return ChoiceValue{static_cast<uint8_t>(brightnessMode)};
        case SettingProperty::ManualViewTimeout: return manualViewTimeoutMs;
        case SettingProperty::BlinkColon: return blinkColon;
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
        case SettingProperty::BlinkColon:
            if (const auto* blink = std::get_if<bool>(&value))
            {
                blinkColon = *blink;
                return true;
            }
            break;
    }
    return false;
}

void EditableSettings::apply(ApplicationConfig& config) const
{
    config.display.brightness.mode = brightnessMode;
    config.display.manualViewTimeoutMs = manualViewTimeoutMs;
    config.display.views.time.blinkColon = blinkColon;
}

bool EditableSettings::operator==(const EditableSettings& other) const
{
    return brightnessMode == other.brightnessMode &&
           manualViewTimeoutMs == other.manualViewTimeoutMs && blinkColon == other.blinkColon;
}
