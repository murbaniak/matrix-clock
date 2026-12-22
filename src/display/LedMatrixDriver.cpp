
#include "LedMatrixDriver.h"

#include <algorithm>
#include <cstring>

#if MATRIX_FLASH_PROTECTION_TRACE
#include "../core/FlashWriteCoordinator.h"
#include <esp_timer.h>

namespace
{
    struct TransmissionTrace
    {
        const int64_t startedUs = esp_timer_get_time();
        FlashProtectionTrace::Submission observed{};
        bool ready = false;

        void beforeShow()
        {
            observed = FlashProtectionTrace::observeSubmission();
        }

        void finish(const FrameBuffer* frame, bool force, bool attempted) const
        {
            if (!observed.generation)
                return;

            const auto durationUs = static_cast<uint32_t>(esp_timer_get_time() - startedUs);
            const MatrixColor* pixels = frame ? frame->data() : nullptr;
            uint32_t checksum = 2166136261u;
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
            {
                const MatrixColor pixel = pixels ? pixels[i] : MatrixColors::Black;
                const uint8_t channels[]{pixel.r, pixel.g, pixel.b, pixel.w};
                for (const auto channel : channels)
                    checksum = (checksum ^ channel) * 16777619u;
            }
            FlashProtectionTrace::submission(
                observed, startedUs, durationUs, checksum, ready, force, frame == nullptr, attempted);
        }
    };
}
#endif

LedMatrixDriver::LedMatrixDriver()
    :
      _brightness(
          BoardConfig::LED_DEFAULT_BRIGHTNESS
      ),
      _powerLimiter(),
      _powerStatus()
{
}

bool LedMatrixDriver::begin()
{
    if (!_backend.begin(BoardConfig::LED_DATA, PayloadBytes))
        return false;

#if defined(WOKWI_SIMULATION)
    // Temporary checkpoints for the intermittent pre-POST software restart stall.
    Serial.println("[STARTUP] LED initialization complete; initial LED transmission begin");
    Serial.flush();
#endif
    const auto result = clear();
#if defined(WOKWI_SIMULATION)
    Serial.println("[STARTUP] Initial LED transmission returned");
    Serial.flush();
#endif
    return result == SubmissionResult::Accepted;
}

// --------------------------------------------------
// Brightness
// --------------------------------------------------

void LedMatrixDriver::setBrightness(
    uint8_t brightness
)
{
    _brightness = brightness;
}

uint8_t LedMatrixDriver::getBrightness() const
{
    return _brightness;
}

uint8_t LedMatrixDriver::getEffectiveBrightness() const
{
    return _powerStatus.effectiveBrightness;
}

const PowerStatus& LedMatrixDriver::getPowerStatus() const
{
    return _powerStatus;
}

// --------------------------------------------------
// Physical pixel mapping
// --------------------------------------------------

uint16_t LedMatrixDriver::physicalIndex(
    uint8_t x,
    uint8_t y
) const
{
    const uint16_t rowOffset =
        y * BoardConfig::MATRIX_WIDTH;

    if ((y % 2) == 0)
    {
        return rowOffset + x;
    }

    return rowOffset +
        BoardConfig::MATRIX_WIDTH - 1 - x;
}

// --------------------------------------------------
// Hardware colour conversion
// --------------------------------------------------

void LedMatrixDriver::serializePixel(uint8_t* destination, const MatrixColor& color)
{
#ifdef WOKWI_SIMULATION
    destination[0] = static_cast<uint8_t>(std::min<int>(255, color.g + color.w));
    destination[1] = static_cast<uint8_t>(std::min<int>(255, color.r + color.w));
    destination[2] = static_cast<uint8_t>(std::min<int>(255, color.b + color.w));
#else
    destination[0] = color.g;
    destination[1] = color.r;
    destination[2] = color.b;
    destination[3] = color.w;
#endif
}

// --------------------------------------------------
// Frame transmission
// --------------------------------------------------

bool LedMatrixDriver::isTransmissionComplete() const
{
    return _backend.poll() == RmtTxBackend::Status::Idle;
}

LedMatrixDriver::SubmissionResult LedMatrixDriver::submitPrepared(bool force, bool& attempted)
{
    switch (_backend.submitStaged(PayloadBytes, force, attempted))
    {
        case RmtTxBackend::SubmitResult::Accepted: return SubmissionResult::Accepted;
        case RmtTxBackend::SubmitResult::Unchanged: return SubmissionResult::Unchanged;
        case RmtTxBackend::SubmitResult::Busy: return SubmissionResult::Busy;
        case RmtTxBackend::SubmitResult::Failed: return SubmissionResult::Failed;
    }
    return SubmissionResult::Failed;
}

LedMatrixDriver::SubmissionResult LedMatrixDriver::show(
    const FrameBuffer& frameBuffer,
    bool force
)
{
#if MATRIX_FLASH_PROTECTION_TRACE
    TransmissionTrace trace;
#endif
    // Determine the maximum permissible brightness
    // for this particular framebuffer.

    _powerStatus = _powerLimiter.evaluate(
        frameBuffer,
        _brightness
    );

    const uint8_t effectiveBrightness =
        _powerStatus.effectiveBrightness;

#if MATRIX_FLASH_PROTECTION_TRACE
    // Poll before writing into staging, since polling can latch a TX fault.
    trace.ready = isTransmissionComplete();
#endif
    auto* payload = _backend.stagingBuffer();
    const auto rows = payload ? BoardConfig::MATRIX_HEIGHT : 0;
    for (uint8_t y = 0;
         y < rows;
         y++)
    {
        for (uint8_t x = 0;
             x < BoardConfig::MATRIX_WIDTH;
             x++)
        {
            const MatrixColor color =
                frameBuffer.getPixel(x, y);

            const MatrixColor scaled =
                color.scaled(effectiveBrightness);

            serializePixel(payload + physicalIndex(x, y) * PixelBytes, scaled);
        }
    }

#if MATRIX_FLASH_PROTECTION_TRACE
    trace.beforeShow();
#endif
    bool attempted = false;
    const auto result = submitPrepared(force, attempted);
#if MATRIX_FLASH_PROTECTION_TRACE
    trace.finish(&frameBuffer, force, attempted);
#endif
    return result;
}

// --------------------------------------------------
// Clear physical display
// --------------------------------------------------

LedMatrixDriver::SubmissionResult LedMatrixDriver::clear(bool force)
{
#if MATRIX_FLASH_PROTECTION_TRACE
    TransmissionTrace trace;
#endif
#if MATRIX_FLASH_PROTECTION_TRACE
    trace.ready = isTransmissionComplete();
#endif
    if (auto* payload = _backend.stagingBuffer())
        std::memset(payload, 0, PayloadBytes);

#if MATRIX_FLASH_PROTECTION_TRACE
    trace.beforeShow();
#endif
    bool attempted = false;
    const auto result = submitPrepared(force, attempted);

    const PowerConfig& config =
        _powerLimiter.getConfig();

    const uint32_t idleCurrentMa =
        static_cast<uint32_t>(
            BoardConfig::PIXEL_COUNT
        ) * config.idleCurrentMa;

    _powerStatus = PowerStatus{};

    _powerStatus.requestedBrightness =
        _brightness;

    _powerStatus.effectiveBrightness =
        _brightness;

    _powerStatus.requestedCurrentMa =
        idleCurrentMa;

    _powerStatus.effectiveCurrentMa =
        idleCurrentMa;

    if (idleCurrentMa > config.currentLimitMa)
    {
        _powerStatus.effectiveBrightness = 0;
        _powerStatus.limitingActive = true;
        _powerStatus.limitAchievable = false;
    }
#if MATRIX_FLASH_PROTECTION_TRACE
    trace.finish(nullptr, force, attempted);
#endif
    return result;
}
