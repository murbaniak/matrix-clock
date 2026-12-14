#pragma once

#include <cstdint>
#include "ContentPresentationConfig.h"
#include "../graphics/MatrixColor.h"

struct AppearancePaint
{
    MatrixColor color = MatrixColors::White;
    uint8_t brightness = 255;
    MatrixColor effectiveColor() const { return color.scaled(brightness); }
    bool operator==(const AppearancePaint& other) const
    {
        return color == other.color && brightness == other.brightness;
    }
};

enum class BackgroundType : uint8_t { Solid, Animated };
enum class BackgroundEffect : uint8_t { Checkerboard };

struct BackgroundAnimationConfig
{
    BackgroundEffect effect = BackgroundEffect::Checkerboard;
    MatrixColor primaryColor = MatrixColors::Blue;
    MatrixColor secondaryColor = MatrixColors::Black;
    uint8_t brightness = 30;
    uint16_t speed = 40;
    bool operator==(const BackgroundAnimationConfig& other) const
    {
        return effect == other.effect && primaryColor == other.primaryColor &&
               secondaryColor == other.secondaryColor && brightness == other.brightness && speed == other.speed;
    }
};

struct GlobalAppearanceConfig
{
    AppearancePaint foreground;
    AppearancePaint solid{MatrixColors::Black, 0};
    BackgroundAnimationConfig animation;
    BackgroundType backgroundType = BackgroundType::Solid;
    bool foregroundEnabled = false;
    bool backgroundEnabled = false;

    bool operator==(const GlobalAppearanceConfig& other) const
    {
        return foreground == other.foreground && solid == other.solid && animation == other.animation &&
               backgroundType == other.backgroundType && foregroundEnabled == other.foregroundEnabled &&
               backgroundEnabled == other.backgroundEnabled;
    }
};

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
    AppearancePaint foregroundPaint() const { return {foregroundColor, foregroundBrightness}; }
    AppearancePaint backgroundPaint() const { return {backgroundColor, backgroundBrightness}; }
    MatrixColor effectiveForeground() const { return foregroundPaint().effectiveColor(); }
    MatrixColor effectiveBackground() const { return backgroundPaint().effectiveColor(); }

    bool operator==(const ViewAppearanceConfig& other) const
    {
        return foregroundColor == other.foregroundColor && backgroundColor == other.backgroundColor &&
               foregroundBrightness == other.foregroundBrightness && backgroundBrightness == other.backgroundBrightness &&
               presentation == other.presentation;
    }
};

struct NormalViewAppearanceConfig : ViewAppearanceConfig
{
    NormalViewAppearanceConfig(MatrixColor foreground = MatrixColors::White,
                               MatrixColor background = MatrixColors::Black,
                               uint8_t foregroundBrightness = 255, uint8_t backgroundBrightness = 0)
        : ViewAppearanceConfig{foreground, background, foregroundBrightness, backgroundBrightness} {}

    BackgroundAnimationConfig animation;
    BackgroundType backgroundType = BackgroundType::Solid;
    bool globalForeground = false;
    bool globalBackground = false;

    bool operator==(const NormalViewAppearanceConfig& other) const
    {
        return ViewAppearanceConfig::operator==(other) && animation == other.animation &&
               backgroundType == other.backgroundType && globalForeground == other.globalForeground &&
               globalBackground == other.globalBackground;
    }
};
