#pragma once

#include <cstdint>

namespace Max6675Protocol
{
    // A negative result represents a fault. D0 is high impedance.
    constexpr float decode(uint16_t word)
    {
        return (word & 0x8006) ? -1.0f : ((word >> 3) & 0x0FFF) * 0.25f;
    }

    constexpr float simulatedTemperature(uint16_t adc, bool fault)
    {
        return fault ? -1.0f : ((adc * 200u + 2047u) / 4095u) * 0.25f;
    }
}
