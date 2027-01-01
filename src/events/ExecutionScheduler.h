#pragma once

#include "EventSchedulerTypes.h"

// Internal permit state. The caller holds the scheduler lock for all operations
// and validates that a consumer index is registered.
class ExecutionScheduler
{
public:
    using ConsumerId = EventSchedulerTypes::ConsumerId;

    class PermitToken
    {
    public:
        constexpr PermitToken() = default;
        explicit constexpr operator bool() const { return _generation != 0; }

    private:
        friend class ExecutionScheduler;
        explicit constexpr PermitToken(uint64_t generation) : _generation(generation) {}
        uint64_t _generation = 0;
    };

    struct Diagnostics
    {
        uint32_t completedOperations = 0;
        uint32_t maxWaitMs = 0;
        uint32_t averageWaitMs = 0;
        uint32_t maxHoldMs = 0;
        uint32_t averageHoldMs = 0;
        ConsumerId activeConsumer = EventSchedulerTypes::InvalidConsumer;
        uint8_t activeOperation = EventSchedulerTypes::NoExecutionOperation;
    };

    ExecutionScheduler() = default;
    ExecutionScheduler(const ExecutionScheduler&) = delete;
    ExecutionScheduler& operator=(const ExecutionScheduler&) = delete;

    bool available() const;
    PermitToken grant(ConsumerId consumer, uint8_t operation, uint32_t admittedMs, uint32_t nowMs);
    // Tokens are local to their issuing scheduler.
    bool release(PermitToken token, uint32_t nowMs);
    Diagnostics diagnostics() const;

private:
    struct Timing
    {
        uint64_t totalMs = 0;
        uint32_t samples = 0;
        uint32_t maxMs = 0;

        void add(uint32_t duration);
        uint32_t average() const;
    };

    static constexpr ConsumerId ConsumerCapacity = 16;
    uint64_t _generation = 0;
    Timing _wait;
    Timing _hold;
    uint32_t _acquiredMs = 0;
    ConsumerId _consumer = EventSchedulerTypes::InvalidConsumer;
    uint8_t _operation = EventSchedulerTypes::NoExecutionOperation;
};
