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

    struct PowerStatistics
    {
        uint64_t firstRetirementUs = 0;
        uint64_t lastAccountedUs = 0;
        uint64_t cumulativeMilliwattMicroseconds = 0;
        uint32_t currentMilliwatts = 0;
        bool valid = false;

        // Sample time uses the same monotonic clock as the retirement timestamps.
        uint64_t energyThrough(uint64_t sampleUs) const;
    };

    struct DisplayStatistics
    {
        uint64_t intervalMs = 0;
        uint64_t sampleMs = 0;
        uint64_t accepted = 0;
        uint64_t completed = 0;
        uint64_t failed = 0;
        uint64_t timedOut = 0;
        float renderingFps = 0;
        float completedFps = 0;
        uint32_t targetFps = 0;
        bool ratesValid = false;
    };

    LedMatrixDriver();

    bool begin();

    bool isTransmissionComplete() const;

    SubmissionResult show(const FrameBuffer& frameBuffer, bool force = false);

    SubmissionResult clear(bool force = false);

    void setBrightness(uint8_t brightness);

    uint8_t getBrightness() const;

    uint8_t getEffectiveBrightness() const;

    const PowerStatus& getPowerStatus() const;
    PowerStatistics powerStatistics() const;
    // Rate fields are unavailable until ratesValid is true.
    DisplayStatistics displayStatistics() const;

private:
    friend class DisplayEngine;

    void setDisplayStatisticsTargetFps(uint32_t targetFps);

    // Called only by the serialized display owner.
    RmtTxBackend::Diagnostics transmissionDiagnostics() const;
    void publishDisplayStatistics(const DisplayStatistics& statistics);

#ifdef WOKWI_SIMULATION
    static constexpr size_t PixelBytes = 3;
#else
    static constexpr size_t PixelBytes = 4;
#endif
    static constexpr size_t PayloadBytes = BoardConfig::PIXEL_COUNT * PixelBytes;
    mutable RmtTxBackend _backend;

    static void serializePixel(uint8_t* destination, const MatrixColor& color);
    SubmissionResult submitPrepared(bool force, bool& attempted, uint32_t milliwatts);
    void accountCompletedPower(uint32_t milliwatts);

    uint8_t _brightness;

    PowerLimiter _powerLimiter;
    PowerStatus _powerStatus;
    mutable portMUX_TYPE _powerStatisticsLock = portMUX_INITIALIZER_UNLOCKED;
    PowerStatistics _powerStatistics;
    DisplayStatistics _displayStatistics;

    uint16_t physicalIndex(
        uint8_t x,
        uint8_t y
    ) const;
};
