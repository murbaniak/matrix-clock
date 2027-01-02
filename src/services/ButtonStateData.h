#pragma once

#include <stdint.h>

enum class ButtonId : uint8_t { Select, Plus, Minus, Set, Aux };
enum class ButtonAction : uint8_t { Pressed, ShortPress, LongPress, Repeat, DoublePress };

struct ButtonStateData
{
    ButtonId id;
    ButtonAction action;
    uint32_t sampleTimeMs = 0; // Low 32 bits of the monotonic sample time.
    uint32_t pressId = 0;      // Per-button counter shared by events from one press.
    uint32_t auxGeneration = 0; // Assignment generation captured on debounced AUX Pressed.
};
