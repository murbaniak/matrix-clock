#include "FlashWriteCoordinator.h"

#include <esp_timer.h>
#include <utility>

#if MATRIX_FLASH_PROTECTION_TRACE
#include <Arduino.h>
#endif

namespace
{
    TickType_t remainingTicks(int64_t deadlineUs)
    {
        const int64_t remainingUs = deadlineUs - esp_timer_get_time();
        if (remainingUs <= 0)
            return 0;

        constexpr uint64_t UsPerSecond = 1000000;
        const uint64_t ticks =
            (static_cast<uint64_t>(remainingUs) * configTICK_RATE_HZ + UsPerSecond - 1) / UsPerSecond;
        return ticks < portMAX_DELAY ? static_cast<TickType_t>(ticks) : portMAX_DELAY - 1;
    }

    class CriticalGuard
    {
    public:
        explicit CriticalGuard(portMUX_TYPE& lock) : _lock(lock)
        {
            portENTER_CRITICAL(&_lock);
        }

        ~CriticalGuard()
        {
            portEXIT_CRITICAL(&_lock);
        }

    private:
        portMUX_TYPE& _lock;
    };
}

#if MATRIX_FLASH_PROTECTION_TRACE
namespace FlashProtectionTrace
{
    namespace
    {
        constexpr uint8_t Capacity = 48;
        constexpr uint8_t SampleCount = 3;
        constexpr const char* Names[] = {
            "request", "admission_closed", "backend_ready", "drain_ack", "acquired", "released",
            "timeout", "cancelled", "resumed", "counts", "samples_superseded",
            "fs_begin", "temp_written", "stage_verified", "rotated", "renamed", "fs_end", "led"
        };
        static_assert(sizeof(Names) / sizeof(Names[0]) == static_cast<unsigned>(Kind::Led) + 1);

        struct Event
        {
            int64_t timeUs;
            uint64_t generation;
            uint32_t a;
            uint32_t b;
            uint32_t c;
            Kind kind;
            uint8_t flags;
        };
        static_assert(sizeof(Event) == 32);

        struct TraceBuffer
        {
            portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
            Event events[Capacity]{};
            uint64_t activeGeneration = 0;
            uint64_t sampleGeneration = 0;
            uint32_t rendered = 0;
            uint32_t suppressed = 0;
            uint32_t unexpected = 0;
            uint32_t dropped = 0;
            uint8_t head = 0;
            uint8_t count = 0;
            uint8_t samplesRemaining = 0;
            bool admissionClosed = false;
            bool protectedNow = false;
        };
        static_assert(sizeof(TraceBuffer) <= 1600);
        TraceBuffer trace;

        // Called with the trace lock held.
        void append(Kind kind, uint64_t generation, uint32_t a = 0, uint32_t b = 0,
                    uint32_t c = 0, uint8_t flags = 0, int64_t timeUs = -1)
        {
            if (trace.count == Capacity)
            {
                ++trace.dropped;
                return;
            }
            trace.events[(trace.head + trace.count) % Capacity] = {
                timeUs < 0 ? esp_timer_get_time() : timeUs, generation, a, b, c, kind, flags
            };
            ++trace.count;
        }
    }

    void record(Kind kind, uint64_t generation, uint32_t detail)
    {
        const CriticalGuard lock(trace.lock);
        switch (kind)
        {
            case Kind::Request:
                trace.activeGeneration = generation;
                trace.rendered = trace.suppressed = trace.unexpected = 0;
                break;
            case Kind::AdmissionClosed:
                if (trace.admissionClosed)
                    return;
                trace.admissionClosed = true;
                break;
            case Kind::DrainAck:
                trace.protectedNow = true;
                break;
            case Kind::Released:
            case Kind::Cancelled:
                trace.protectedNow = false;
                break;
            case Kind::Resumed:
                append(Kind::Counts, generation, trace.rendered, trace.suppressed, trace.unexpected);
                if (trace.samplesRemaining)
                    append(Kind::SamplesSuperseded, trace.sampleGeneration, trace.samplesRemaining);
                trace.activeGeneration = 0;
                trace.admissionClosed = false;
                trace.sampleGeneration = generation;
                trace.samplesRemaining = SampleCount;
                break;
            default:
                break;
        }
        append(kind, generation, detail);
    }

    void storage(Kind kind, uint32_t detail)
    {
        const CriticalGuard lock(trace.lock);
        if (trace.protectedNow)
            append(kind, trace.activeGeneration, detail);
    }

    void frame(bool rendered, bool suppressed)
    {
        const CriticalGuard lock(trace.lock);
        trace.rendered += rendered && trace.protectedNow;
        trace.suppressed += suppressed && trace.admissionClosed;
    }

    Submission observeSubmission()
    {
        const CriticalGuard lock(trace.lock);
        if (trace.protectedNow)
            return {trace.activeGeneration, true};
        return {trace.samplesRemaining ? trace.sampleGeneration : 0, false};
    }

    void submission(Submission observed, int64_t startedUs, uint32_t elapsedUs, uint32_t checksum,
                    bool ready, bool forced, bool off, bool requested)
    {
        const CriticalGuard lock(trace.lock);
        uint32_t sample = 0;
        if (observed.protectedAtSubmission)
            trace.unexpected += requested;
        else if (requested && trace.samplesRemaining)
        {
            sample = SampleCount + 1 - trace.samplesRemaining;
            --trace.samplesRemaining;
        }
        const uint8_t flags = ready | (forced << 1) | (off << 2) | (requested << 3) |
                              (observed.protectedAtSubmission << 4);
        append(Kind::Led, observed.generation, elapsedUs, checksum, sample, flags, startedUs);
    }

    void flush()
    {
        // Only the display task consumes records. Keep each dump within the
        // current serial capacity so the trace does not wait for UART space.
        for (uint8_t i = 0; i < Capacity; ++i)
        {
            Event event{};
            uint32_t dropped;
            {
                const CriticalGuard lock(trace.lock);
                if (trace.activeGeneration || trace.samplesRemaining || (!trace.count && !trace.dropped))
                    return;
                dropped = trace.dropped;
                if (!dropped)
                    event = trace.events[trace.head];
            }

            char line[128];
            const int length = dropped
                ? snprintf(line, sizeof(line), "[FLASH TRACE] dropped=%lu static_bytes=%u\r\n",
                           static_cast<unsigned long>(dropped), unsigned(sizeof(trace)))
                : snprintf(line, sizeof(line), "[FLASH TRACE] %lld %llu %s %lu %lu %lu %u\r\n",
                           static_cast<long long>(event.timeUs), static_cast<unsigned long long>(event.generation),
                           Names[static_cast<unsigned>(event.kind)], static_cast<unsigned long>(event.a),
                           static_cast<unsigned long>(event.b), static_cast<unsigned long>(event.c),
                           unsigned(event.flags));
            if (length <= 0 || length >= static_cast<int>(sizeof(line)) || Serial.availableForWrite() < length)
                return;

            Serial.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(length));
            const CriticalGuard lock(trace.lock);
            if (dropped)
                trace.dropped -= dropped;
            else
            {
                trace.head = (trace.head + 1) % Capacity;
                --trace.count;
            }
        }
    }
}
#endif

FlashWriteGuard::FlashWriteGuard(FlashWriteCoordinator& coordinator, uint64_t generation)
    : _coordinator(&coordinator), _generation(generation)
{
}

FlashWriteGuard::~FlashWriteGuard()
{
    release();
}

FlashWriteGuard::FlashWriteGuard(FlashWriteGuard&& other) noexcept
    : _coordinator(std::exchange(other._coordinator, nullptr)), _generation(other._generation)
{
}

FlashWriteGuard& FlashWriteGuard::operator=(FlashWriteGuard&& other) noexcept
{
    if (this != &other)
    {
        release();
        _coordinator = std::exchange(other._coordinator, nullptr);
        _generation = other._generation;
    }
    return *this;
}

void FlashWriteGuard::release()
{
    if (auto* coordinator = std::exchange(_coordinator, nullptr))
        coordinator->release(_generation);
}

FlashWriteCoordinator::FlashWriteCoordinator()
    : _writerMutex(xSemaphoreCreateMutexStatic(&_writerMutexStorage)),
      _stateChanged(xSemaphoreCreateBinaryStatic(&_stateChangedStorage))
{
}

FlashWriteGuard FlashWriteCoordinator::acquire(uint32_t timeoutMs)
{
    const int64_t deadlineUs = esp_timer_get_time() + static_cast<int64_t>(timeoutMs) * 1000;
    if (xSemaphoreTake(_writerMutex, remainingTicks(deadlineUs)) != pdTRUE)
    {
#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::record(FlashProtectionTrace::Kind::Timeout, 0, timeoutMs);
#endif
        const CriticalGuard lock(_lock);
        ++_statistics.acquisitionTimeouts;
        return {};
    }

    auto guard = acquireSerialized(deadlineUs);
    xSemaphoreGive(_writerMutex);
    return guard;
}

FlashWriteGuard FlashWriteCoordinator::acquireSerialized(int64_t deadlineUs)
{
    uint64_t generation = 0;
    for (;;)
    {
        {
            const CriticalGuard lock(_lock);
            if (esp_timer_get_time() >= deadlineUs)
            {
                ++_statistics.acquisitionTimeouts;
                if (generation)
                    _state = State::ResumeRequested;
#if MATRIX_FLASH_PROTECTION_TRACE
                using namespace FlashProtectionTrace;
                record(Kind::Timeout, generation);
                if (generation)
                    record(Kind::Cancelled, generation);
#endif
                return {};
            }

            if (generation && _state == State::Protected)
            {
#if MATRIX_FLASH_PROTECTION_TRACE
                FlashProtectionTrace::record(FlashProtectionTrace::Kind::Acquired, generation);
#endif
                _guardGrantedAtUs = static_cast<uint64_t>(esp_timer_get_time());
                ++_statistics.successfulAcquisitions;
                return FlashWriteGuard(*this, generation);
            }

            if (_state == State::Idle)
            {
                if (_generation == UINT64_MAX)
                    return {};
                generation = ++_generation;
                _state = State::DrainRequested;
#if MATRIX_FLASH_PROTECTION_TRACE
                FlashProtectionTrace::record(FlashProtectionTrace::Kind::Request, generation);
#endif
            }
        }

        // Signals can coalesce or outlive a request. The state above decides ownership.
        const auto ticks = remainingTicks(deadlineUs);
        if (ticks)
            xSemaphoreTake(_stateChanged, ticks);
    }
}

bool FlashWriteCoordinator::protects(const FlashWriteGuard& guard) const
{
    const CriticalGuard lock(_lock);
    return guard._coordinator == this && _state == State::Protected &&
           guard._generation == _generation;
}

FlashWriteCoordinator::Statistics FlashWriteCoordinator::statistics() const
{
    const CriticalGuard lock(_lock);
    return _statistics;
}

FlashWriteCoordinator::Status FlashWriteCoordinator::status() const
{
    const CriticalGuard lock(_lock);
    return {_state, _state == State::Idle ? 0 : _generation};
}

bool FlashWriteCoordinator::acknowledgeDrain(uint64_t generation)
{
    {
        const CriticalGuard lock(_lock);
        if (_state != State::DrainRequested || _generation != generation)
            return false;
        _state = State::Protected;
#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::record(FlashProtectionTrace::Kind::DrainAck, generation);
#endif
    }
    xSemaphoreGive(_stateChanged);
    return true;
}

bool FlashWriteCoordinator::completeResume(uint64_t generation)
{
    {
        const CriticalGuard lock(_lock);
        if (_state != State::ResumeRequested || _generation != generation)
            return false;
        _state = State::Idle;
#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::record(FlashProtectionTrace::Kind::Resumed, generation);
#endif
    }
    xSemaphoreGive(_stateChanged);
    return true;
}

void FlashWriteCoordinator::release(uint64_t generation)
{
    const CriticalGuard lock(_lock);
    if (_state == State::Protected && _generation == generation)
    {
        const auto heldUs = static_cast<uint64_t>(esp_timer_get_time()) - _guardGrantedAtUs;
        _state = State::ResumeRequested;
        ++_statistics.completedCycles;
        auto& totalUs = _statistics.totalProtectedUs;
        totalUs += heldUs > UINT64_MAX - totalUs ? UINT64_MAX - totalUs : heldUs;
        if (heldUs > _statistics.maxProtectedUs)
            _statistics.maxProtectedUs = heldUs;
#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::record(FlashProtectionTrace::Kind::Released, generation);
#endif
    }
}
