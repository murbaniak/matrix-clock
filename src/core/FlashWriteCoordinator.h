#pragma once

#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <freertos/semphr.h>

class FlashWriteCoordinator;

#if MATRIX_FLASH_PROTECTION_TRACE
namespace FlashProtectionTrace
{
    enum class Kind : uint8_t
    {
        Request, AdmissionClosed, BackendReady, DrainAck, Acquired, Released,
        Timeout, Cancelled, Resumed, Counts, SamplesSuperseded,
        FsBegin, TempWritten, StageVerified, Rotated, Renamed, FsEnd, Led
    };

    struct Submission
    {
        uint64_t generation;
        bool protectedAtSubmission;
    };

    void record(Kind kind, uint64_t generation, uint32_t detail = 0);
    void storage(Kind kind, uint32_t detail = 0);
    void frame(bool rendered, bool suppressed);
    Submission observeSubmission();
    void submission(Submission observed, int64_t startedUs, uint32_t elapsedUs, uint32_t checksum,
                    bool ready, bool forced, bool off, bool requested);
    void flush();
}
#endif

class FlashWriteGuard
{
public:
    FlashWriteGuard() = default;
    ~FlashWriteGuard();
    FlashWriteGuard(const FlashWriteGuard&) = delete;
    FlashWriteGuard& operator=(const FlashWriteGuard&) = delete;
    FlashWriteGuard(FlashWriteGuard&& other) noexcept;
    FlashWriteGuard& operator=(FlashWriteGuard&& other) noexcept;

    explicit operator bool() const { return _coordinator != nullptr; }

private:
    friend class FlashWriteCoordinator;
    FlashWriteGuard(FlashWriteCoordinator& coordinator, uint64_t generation);
    void release();

    FlashWriteCoordinator* _coordinator = nullptr;
    uint64_t _generation = 0;
};

class FlashWriteCoordinator
{
public:
    enum class State : uint8_t { Idle, DrainRequested, Protected, ResumeRequested };

    struct Status
    {
        State state = State::Idle;
        uint64_t generation = 0;
    };

    struct Statistics
    {
        uint64_t successfulAcquisitions = 0;
        uint64_t completedCycles = 0;
        uint64_t acquisitionTimeouts = 0;
        uint64_t totalProtectedUs = 0;
        uint64_t maxProtectedUs = 0;
    };

    static constexpr uint32_t DefaultTimeoutMs = 250;

    // The coordinator must outlive all guards and callers. All calls are task-context only.
    FlashWriteCoordinator();
    FlashWriteCoordinator(const FlashWriteCoordinator&) = delete;
    FlashWriteCoordinator& operator=(const FlashWriteCoordinator&) = delete;

    // The timeout covers writer contention, any prior resumption, and the drain.
    // Pass an existing guard by reference for nested writes.
    FlashWriteGuard acquire(uint32_t timeoutMs = DefaultTimeoutMs);
    bool protects(const FlashWriteGuard& guard) const;
    Statistics statistics() const;

    // One display task owns submission and the handshake. Close submission before
    // draining and keep it closed through the matching resume handshake.
    Status status() const;
    bool acknowledgeDrain(uint64_t generation);

    // Handle ResumeRequested even if the task never saw its DrainRequested.
    // Complete the matching handshake before reopening submission.
    bool completeResume(uint64_t generation);

private:
    friend class FlashWriteGuard;
    FlashWriteGuard acquireSerialized(int64_t deadlineUs);
    void release(uint64_t generation);

    mutable portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    State _state = State::Idle;
    uint64_t _generation = 0;
    Statistics _statistics;
    uint64_t _guardGrantedAtUs = 0;

    StaticSemaphore_t _writerMutexStorage;
    StaticSemaphore_t _stateChangedStorage;
    SemaphoreHandle_t const _writerMutex;
    SemaphoreHandle_t const _stateChanged;
};
