#pragma once

#include "SettingsTransaction.h"
#include "../display/effects/EffectRegistry.h"

namespace BackgroundMenuSettings
{
    enum Field : uint8_t { Type, SolidColor, SolidBrightness, Effect, Primary, Secondary, Brightness, Speed, FieldCount };
    constexpr size_t TargetCount = NormalViewCount + 1;

    constexpr SettingProperty property(size_t target, Field field)
    {
        return static_cast<SettingProperty>(static_cast<unsigned>(SettingProperty::BackgroundMenuFirst) +
                                            target * FieldCount + field);
    }

    inline bool decode(SettingProperty input, size_t& target, Field& field)
    {
        const auto offset = static_cast<unsigned>(input) - static_cast<unsigned>(SettingProperty::BackgroundMenuFirst);
        target = offset / FieldCount;
        field = static_cast<Field>(offset % FieldCount);
        return target < TargetCount;
    }

    struct Values
    {
        BackgroundType type = BackgroundType::Solid;
        AppearancePaint solid{MatrixColors::Black, 0};
        BackgroundAnimationConfig animation;

        SettingValue get(Field field) const
        {
            const auto choice = [](MatrixColor color) {
                for (uint8_t i = 0; i < CustomAppearanceColor; ++i)
                    if (MenuAppearanceColors[i] == color)
                        return ChoiceValue{i};
                return ChoiceValue{CustomAppearanceColor};
            };
            switch (field)
            {
                case Type: return ChoiceValue{static_cast<uint8_t>(type)};
                case SolidColor: return choice(solid.color);
                case SolidBrightness: return uint32_t{solid.brightness};
                case Effect: return ChoiceValue{static_cast<uint8_t>(animation.effect)};
                case Primary: return choice(animation.primaryColor);
                case Secondary: return choice(animation.secondaryColor);
                case Brightness: return uint32_t{animation.brightness};
                case Speed: return uint32_t{animation.speed};
                default: return {};
            }
        }

        bool set(Field field, const SettingValue& value)
        {
            if (const auto* choice = std::get_if<ChoiceValue>(&value))
            {
                if (field == Type && choice->code <= static_cast<uint8_t>(BackgroundType::Animated))
                    type = static_cast<BackgroundType>(choice->code);
                else if (field == Effect && EffectRegistry::find(static_cast<BackgroundEffect>(choice->code)))
                    animation.effect = static_cast<BackgroundEffect>(choice->code);
                else if ((field == SolidColor || field == Primary || field == Secondary) &&
                         choice->code <= CustomAppearanceColor)
                {
                    if (choice->code < CustomAppearanceColor)
                        (field == SolidColor ? solid.color : field == Primary ? animation.primaryColor :
                            animation.secondaryColor) = MenuAppearanceColors[choice->code];
                }
                else return false;
                return true;
            }
            if (const auto* number = std::get_if<uint32_t>(&value))
            {
                if ((field == SolidBrightness || field == Brightness) && *number <= UINT8_MAX)
                    (field == SolidBrightness ? solid.brightness : animation.brightness) = *number;
                else if (field == Speed && *number >= 1 && *number <= 100)
                    animation.speed = *number;
                else return false;
                return true;
            }
            return false;
        }
    };

    inline Values read(const DisplayConfig& display, size_t target)
    {
        if (!target)
            return {display.appearance.backgroundType, display.appearance.solid, display.appearance.animation};
        const auto& local = *display.views.appearances()[target - 1];
        return {local.backgroundType, local.backgroundPaint(), local.animation};
    }

    inline void apply(DisplayConfig& display, size_t target, const Values& values)
    {
        if (!target)
        {
            display.appearance.backgroundType = values.type;
            display.appearance.solid = values.solid;
            display.appearance.animation = values.animation;
        }
        else
        {
            auto& local = *display.views.appearances()[target - 1];
            local.backgroundType = values.type;
            local.backgroundColor = values.solid.color;
            local.backgroundBrightness = values.solid.brightness;
            local.animation = values.animation;
        }
    }
}
