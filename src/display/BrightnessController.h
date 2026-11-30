
#pragma once

#include <cstdint>

class BrightnessController
{
public:
    explicit BrightnessController(
        uint8_t initialBrightness = 255
    );

    void setImmediate(uint8_t brightness);

    void setTarget(
        uint8_t brightness,
        uint64_t nowMs,
        uint32_t durationMs
    );

    bool update(uint64_t nowMs);

    uint8_t getCurrent() const;

    uint8_t getTarget() const;

    bool isTransitioning() const;

private:
    uint8_t _current;
    uint8_t _target;
    uint8_t _start;

    uint64_t _startMs;
    uint32_t _durationMs;

    bool _transitioning;
};
