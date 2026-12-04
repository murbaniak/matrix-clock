#pragma once

#include <cstdint>

enum class ContentAlignment : uint8_t { Left, Center, Right };
enum class ContentOverflow : uint8_t { Clip, Scroll };
enum class ScrollMode : uint8_t { Once, Loop, Bounce };

struct ContentPresentationConfig
{
    ContentAlignment alignment = ContentAlignment::Center;
    ContentOverflow overflow = ContentOverflow::Clip;
    ScrollMode scrollMode = ScrollMode::Bounce;
    uint16_t scrollSpeed = 10;
    uint32_t scrollStartDelayMs = 1000;
    uint32_t scrollEndDelayMs = 1000;
    uint16_t scrollGapPixels = 5;

    bool operator==(const ContentPresentationConfig& other) const
    {
        return alignment == other.alignment && overflow == other.overflow &&
               scrollMode == other.scrollMode && scrollSpeed == other.scrollSpeed &&
               scrollStartDelayMs == other.scrollStartDelayMs &&
               scrollEndDelayMs == other.scrollEndDelayMs && scrollGapPixels == other.scrollGapPixels;
    }
};
