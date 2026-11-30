
#include "PowerLimiter.h"

PowerLimiter::PowerLimiter(
    const PowerConfig& config
)
    : _config(config)
{
}

const PowerConfig& PowerLimiter::getConfig() const
{
    return _config;
}

// --------------------------------------------------
// Current estimation
// --------------------------------------------------

uint32_t PowerLimiter::estimateCurrentMa(
    const FrameBuffer& frameBuffer,
    uint8_t brightness
) const
{
    const MatrixColor* pixels =
        frameBuffer.data();

    uint64_t channelCurrent = 0;

    for (uint16_t i = 0;
         i < FrameBuffer::PixelCount;
         i++)
    {
        const MatrixColor color =
            pixels[i].scaled(brightness);

        channelCurrent +=
            static_cast<uint32_t>(color.r) *
            _config.redCurrentMa;

        channelCurrent +=
            static_cast<uint32_t>(color.g) *
            _config.greenCurrentMa;

        channelCurrent +=
            static_cast<uint32_t>(color.b) *
            _config.blueCurrentMa;

        channelCurrent +=
            static_cast<uint32_t>(color.w) *
            _config.whiteCurrentMa;
    }

    // Round estimated channel current upwards.
    const uint32_t activeCurrentMa =
        static_cast<uint32_t>(
            (channelCurrent + 254ULL) / 255ULL
        );

    // All powered LEDs consume idle current,
    // including LEDs displaying black.
    const uint32_t idleCurrentMa =
        static_cast<uint32_t>(
            FrameBuffer::PixelCount
        ) * _config.idleCurrentMa;

    return idleCurrentMa + activeCurrentMa;
}

// --------------------------------------------------
// Power limiting
// --------------------------------------------------

PowerStatus PowerLimiter::evaluate(
    const FrameBuffer& frameBuffer,
    uint8_t brightness
) const
{
    PowerStatus status;

    status.requestedBrightness = brightness;
    status.effectiveBrightness = brightness;

    status.requestedCurrentMa =
        estimateCurrentMa(
            frameBuffer,
            brightness
        );

    status.effectiveCurrentMa =
        status.requestedCurrentMa;

    // Fast path: no limiting required.
    if (status.requestedCurrentMa <=
        _config.currentLimitMa)
    {
        return status;
    }

    status.limitingActive = true;

    const uint32_t idleCurrentMa =
        static_cast<uint32_t>(
            FrameBuffer::PixelCount
        ) * _config.idleCurrentMa;

    // A brightness of zero cannot eliminate
    // the idle current of powered LEDs.
    if (idleCurrentMa > _config.currentLimitMa)
    {
        status.effectiveBrightness = 0;
        status.effectiveCurrentMa = idleCurrentMa;
        status.limitAchievable = false;

        return status;
    }

    // Find the highest permissible brightness.
    uint16_t low = 0;
    uint16_t high = brightness;

    while (low < high)
    {
        const uint16_t middle =
            (low + high + 1) / 2;

        const uint32_t currentMa =
            estimateCurrentMa(
                frameBuffer,
                static_cast<uint8_t>(middle)
            );

        if (currentMa <= _config.currentLimitMa)
        {
            low = middle;
        }
        else
        {
            high = middle - 1;
        }
    }

    status.effectiveBrightness =
        static_cast<uint8_t>(low);

    status.effectiveCurrentMa =
        estimateCurrentMa(
            frameBuffer,
            status.effectiveBrightness
        );

    return status;
}
