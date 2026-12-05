#pragma once

#include <cstdint>
#include "ContentPresentationConfig.h"
#include "../graphics/MatrixColor.h"

struct ViewAppearanceConfig
{
    MatrixColor foregroundColor = MatrixColors::White;
    MatrixColor backgroundColor = MatrixColors::Black;
    uint8_t foregroundBrightness = 255;
    uint8_t backgroundBrightness = 0;
    ContentPresentationConfig presentation;

    static ViewAppearanceConfig overlay(MatrixColor foreground)
    {
        return {foreground, MatrixColors::Black, 255, 0,
                {ContentAlignment::Center, ContentOverflow::Scroll, ScrollMode::Bounce, 10, 500, 500, 5}};
    }

    MatrixColor applyForeground(MatrixColor color) const { return color.scaled(foregroundBrightness); }
    MatrixColor effectiveForeground() const { return applyForeground(foregroundColor); }
    MatrixColor effectiveBackground() const { return backgroundColor.scaled(backgroundBrightness); }

    bool operator==(const ViewAppearanceConfig& other) const
    {
        return foregroundColor == other.foregroundColor && backgroundColor == other.backgroundColor &&
               foregroundBrightness == other.foregroundBrightness && backgroundBrightness == other.backgroundBrightness &&
               presentation == other.presentation;
    }
};
