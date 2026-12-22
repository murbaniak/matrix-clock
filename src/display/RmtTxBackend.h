#pragma once

#include <stddef.h>
#include <stdint.h>

// All public calls belong to one serialized task-context owner. Initialize,
// recover and shut down on the same core that owns the RMT allocation.
class RmtTxBackend
{
public:
    enum class SubmitResult : uint8_t { Accepted, Unchanged, Busy, Failed };
    enum class Status : uint8_t { Uninitialized, Idle, Busy, Faulted };

    struct Diagnostics
    {
        uint32_t accepted = 0;
        uint32_t completed = 0;
        uint32_t failed = 0;
        size_t lastSymbolCount = 0;
    };

    RmtTxBackend() = default;
    ~RmtTxBackend();
    RmtTxBackend(const RmtTxBackend&) = delete;
    RmtTxBackend& operator=(const RmtTxBackend&) = delete;

    bool begin(int gpio, size_t payloadCapacity);

    // Accepted means queued. Busy retains the latest staged payload.
    SubmitResult submit(const uint8_t* payload, size_t length, bool force = false);

    // Write up to the configured capacity, then immediately call submitStaged.
    // The pointer is valid only for the serialized task owner until submission.
    uint8_t* stagingBuffer();
    SubmitResult submitStaged(size_t length, bool force, bool& attempted);
    SubmitResult retryPending();

    // Only Idle establishes quiescence. Polling never waits for an active frame.
    Status poll();
    // Startup/recovery operations. A missed completion deadline faults the backend.
    bool waitForCompletion(uint32_t timeoutMs);
    bool recover(uint32_t timeoutMs);
    bool shutdown(uint32_t timeoutMs);
    Diagnostics diagnostics() const;

private:
    struct State;
    State* _state = nullptr;
    Diagnostics _diagnostics;
    uint32_t _lastErrorMs = 0;
    bool _errorLogged = false;

    SubmitResult tryPending(bool& attempted);
    bool drain(uint32_t timeoutMs);
    bool releaseResources();
    void failTransaction(const char* operation, int error, bool reportImmediately = false);
    void logError(const char* operation, int error, bool reportImmediately = false);
};
