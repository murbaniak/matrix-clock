#pragma once

#include "BackgroundMenuSettings.h"

namespace TemperatureForegroundMenu
{
    constexpr unsigned First = static_cast<unsigned>(SettingProperty::BackgroundMenuFirst) +
        BackgroundMenuSettings::TargetCount * BackgroundMenuSettings::FieldCount;
    constexpr unsigned Fields = 3 + 2 * TemperatureForeground::Count;
    static_assert(First + 2 * Fields <= 256);

    constexpr SettingProperty property(size_t target, unsigned field)
    {
        return static_cast<SettingProperty>(First + target * Fields + field);
    }

    inline bool decode(SettingProperty property, size_t& target, unsigned& field)
    {
        const auto offset = static_cast<unsigned>(property) - First;
        target = offset / Fields;
        field = offset % Fields;
        return target < 2;
    }

    struct Values
    {
        TemperatureForeground gradient;
        AppearancePaint fixed;

        SettingValue get(unsigned field) const
        {
            if (field == 0) return ChoiceValue{static_cast<uint8_t>(gradient.temperatureDependent)};
            if (field == 2) return uint32_t{fixed.brightness};
            if (field >= 3 && field % 2)
                return static_cast<uint32_t>(gradient.anchors[(field - 3) / 2].tenthsC - TemperatureForeground::Minimum);
            BackgroundMenuSettings::Values paint;
            paint.solid.color = field == 1 ? fixed.color : gradient.anchors[(field - 3) / 2].color;
            return paint.get(BackgroundMenuSettings::SolidColor);
        }

        bool set(unsigned field, const SettingValue& value)
        {
            const auto* choice = std::get_if<ChoiceValue>(&value);
            const auto* number = std::get_if<uint32_t>(&value);
            if (field == 0 && choice && choice->code <= 1)
                gradient.temperatureDependent = choice->code != 0;
            else if (field == 2 && number && *number <= 255)
                fixed.brightness = *number;
            else if (field >= 3 && field % 2 && number &&
                     *number <= TemperatureForeground::Maximum - TemperatureForeground::Minimum)
                gradient.anchors[(field - 3) / 2].tenthsC = static_cast<int>(*number) + TemperatureForeground::Minimum;
            else if ((field == 1 || (field >= 4 && field % 2 == 0)) && choice)
            {
                auto& color = field == 1 ? fixed.color : gradient.anchors[(field - 3) / 2].color;
                BackgroundMenuSettings::Values paint;
                paint.solid.color = color;
                if (!paint.set(BackgroundMenuSettings::SolidColor, value))
                    return false;
                color = paint.solid.color;
            }
            else
                return false;
            return gradient.valid();
        }
    };

    inline const TemperatureViewConfig& view(const DisplayConfig& display, size_t target)
    {
        return target == 0 ? display.views.indoor : display.views.outdoor;
    }

    inline Values read(const DisplayConfig& display, size_t target)
    {
        const auto& source = view(display, target);
        return {source.foreground, source.appearance.foregroundPaint()};
    }

    inline void apply(DisplayConfig& display, size_t target, const Values& values)
    {
        auto& destination = target == 0 ? display.views.indoor : display.views.outdoor;
        destination.foreground = values.gradient;
        destination.appearance.foregroundColor = values.fixed.color;
        destination.appearance.foregroundBrightness = values.fixed.brightness;
    }
}
