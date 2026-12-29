#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

namespace AutomaticCorrection
{
    constexpr int Minimum = 20;
    constexpr int Maximum = 200;
    constexpr int Default = 100;
    constexpr int Step = 10;
}

enum class BrightnessMode : uint8_t
{
    Manual,
    Automatic
};

struct BrightnessCurvePoint
{
    float lux = 0.0f;
    uint8_t brightnessPercent = 0;
};

struct BrightnessConfig
{
    static constexpr uint8_t MinGammaTenths = 10;
    static constexpr uint8_t MaxGammaTenths = 30;

    BrightnessMode mode = BrightnessMode::Automatic;

    uint8_t manualPercent = 25;
    uint8_t automaticCorrectionPercent = AutomaticCorrection::Default;
    uint8_t gammaTenths = MinGammaTenths;

    uint8_t minBrightnessPercent = 1;
    uint8_t maxBrightnessPercent = 100;
    uint8_t fallbackBrightnessPercent = 20;

    struct Filter
    {
        uint32_t riseTimeConstantMs = 2000;
        uint32_t fallTimeConstantMs = 5000;
    } filter;

    struct Hysteresis
    {
        uint8_t absoluteLevels = 1;
        uint8_t relativePercent = 3;
    } hysteresis;

    uint32_t transitionMs = 500;

    uint8_t curvePointCount = 10;

    BrightnessCurvePoint curve[
        ConfigurationLimits::MaxBrightnessCurvePoints
    ] =
    {
        {    0.0f,   1 },
        {    1.0f,   2 },
        {    5.0f,   4 },
        {   10.0f,   6 },
        {   25.0f,  10 },
        {   50.0f,  15 },
        {  100.0f,  25 },
        {  250.0f,  45 },
        {  500.0f,  70 },
        { 1000.0f, 100 }
    };

    bool sameAutomaticPolicy(const BrightnessConfig& other) const
    {
        if (gammaTenths != other.gammaTenths ||
            minBrightnessPercent != other.minBrightnessPercent ||
            maxBrightnessPercent != other.maxBrightnessPercent ||
            fallbackBrightnessPercent != other.fallbackBrightnessPercent ||
            filter.riseTimeConstantMs != other.filter.riseTimeConstantMs ||
            filter.fallTimeConstantMs != other.filter.fallTimeConstantMs ||
            hysteresis.absoluteLevels != other.hysteresis.absoluteLevels ||
            hysteresis.relativePercent != other.hysteresis.relativePercent ||
            transitionMs != other.transitionMs || curvePointCount != other.curvePointCount)
            return false;

        for (uint8_t i = 0; i < curvePointCount; ++i)
        {
            if (curve[i].lux != other.curve[i].lux ||
                curve[i].brightnessPercent != other.curve[i].brightnessPercent)
                return false;
        }
        return true;
    }
};
