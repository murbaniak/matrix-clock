#pragma once

#include <stdint.h>

enum class ButtonId : uint8_t { Select, Plus, Minus, Set, Aux };
enum class ButtonAction : uint8_t { Pressed, ShortPress, LongPress, Repeat };

struct ButtonEvent
{
    ButtonId id;
    ButtonAction action;
};
