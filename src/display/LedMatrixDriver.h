#pragma once

#include <Arduino.h>

#include "RmtTxBackend.h"
#include "BoardConfig.h"
#include "../graphics/FrameBuffer.h"
#include "../graphics/MatrixColor.h"
#include "PowerLimiter.h"

class LedMatrixDriver
{
public:
    enum class SubmissionResult : uint8_t { Accepted, Unchanged, Busy, Failed };

    LedMatrixDriver();

    bool begin();

    bool isTransmissionComplete() const;

    SubmissionResult show(const FrameBuffer& frameBuffer, bool force = false);

    SubmissionResult clear(bool force = false);

    void setBrightness(uint8_t brightness);

    uint8_t getBrightness() const;

    uint8_t getEffectiveBrightness() const;

    const PowerStatus& getPowerStatus() const;

private:

#ifdef WOKWI_SIMULATION
    static constexpr size_t PixelBytes = 3;
#else
    static constexpr size_t PixelBytes = 4;
#endif
    static constexpr size_t PayloadBytes = BoardConfig::PIXEL_COUNT * PixelBytes;
    mutable RmtTxBackend _backend;

    static void serializePixel(uint8_t* destination, const MatrixColor& color);
    SubmissionResult submitPrepared(bool force, bool& attempted);

    uint8_t _brightness;

    PowerLimiter _powerLimiter;
    PowerStatus _powerStatus;

    uint16_t physicalIndex(
        uint8_t x,
        uint8_t y
    ) const;
};
