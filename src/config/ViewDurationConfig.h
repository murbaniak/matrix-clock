#pragma once

#include <cstdint>

enum class ViewDurationPolicy : uint8_t { Timed, Content, Extended };

struct ViewDurationConfig
{
    ViewDurationPolicy policy = ViewDurationPolicy::Timed;
    uint32_t minimumDurationMs = 3000;
    uint32_t maximumDurationMs = 120000;

    bool elapsed(uint64_t visibleMs, uint32_t baseMs, bool presented) const
    {
        switch (policy)
        {
            case ViewDurationPolicy::Content:
                return visibleMs >= maximumDurationMs || (presented && visibleMs >= minimumDurationMs);
            case ViewDurationPolicy::Extended:
            {
                const uint32_t deadline = baseMs > maximumDurationMs ? baseMs : maximumDurationMs;
                return visibleMs >= deadline || (presented && visibleMs >= baseMs);
            }
            case ViewDurationPolicy::Timed:
                return visibleMs >= baseMs;
        }
        return false;
    }
};
