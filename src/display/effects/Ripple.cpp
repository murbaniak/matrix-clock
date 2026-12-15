#include "EffectMath.h"
#include <array>

namespace
{
    constexpr int CenterX = FrameBuffer::Width / 2;
    constexpr int CenterY = FrameBuffer::Height / 2;
    constexpr auto RadialPhase = [] {
        std::array<std::array<uint16_t, CenterX + 1>, CenterY + 1> table{};
        for (int y = 0; y <= CenterY; ++y)
            for (int x = 0; x <= CenterX; ++x)
            {
                // A wavelength of eight pixels. Evaluate distance once at compile time.
                const uint32_t squared = (x * x + y * y) * 64U * 64U;
                uint32_t root = 0;
                while ((root + 1) * (root + 1) <= squared)
                    ++root;
                table[y][x] = root;
            }
        return table;
    }();
}

void EffectRegistry::ripple(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto phase = EffectMath::phase512(elapsedMs, EffectMath::period(config.speed, 8000, 1500));
    for (int y = 0; y < FrameBuffer::Height; ++y)
        for (int x = 0; x < FrameBuffer::Width; ++x)
        {
            const int dx = x < CenterX ? CenterX - x : x - CenterX;
            const int dy = y < CenterY ? CenterY - y : y - CenterY;
            buffer.setPixel(x, y, EffectMath::paint(config, EffectMath::smoothWave(RadialPhase[dy][dx] - phase)));
        }
}
