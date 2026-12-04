#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

enum class BrightnessMode : uint8_t
{
    Manual,
    Automatic
};

struct BrightnessCurvePoint
{
    float lux = 0.0f;
    uint8_t level = 0;
};

struct BrightnessConfig
{
    BrightnessMode mode = BrightnessMode::Automatic;

    uint8_t manualPercent = 25;
    uint8_t automaticCorrectionPercent = 100;

    uint8_t minimumLevel = 2;
    uint8_t maximumLevel = 255;

    uint8_t fallbackLevel = 64;

    uint8_t deadband = 2;

    uint32_t transitionMs = 500;

    uint8_t curvePointCount = 7;

    BrightnessCurvePoint curve[
        ConfigurationLimits::MaxBrightnessCurvePoints
    ] =
    {
        {    0.0f,   2 },
        {    5.0f,   5 },
        {   20.0f,  15 },
        {  100.0f,  40 },
        {  300.0f,  80 },
        { 1000.0f, 160 },
        { 2000.0f, 255 }
    };
};