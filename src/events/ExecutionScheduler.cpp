#include "ExecutionScheduler.h"

#include <limits>

bool ExecutionScheduler::available() const
{
    return _operation == EventSchedulerTypes::NoExecutionOperation &&
           _generation != std::numeric_limits<uint64_t>::max();
}

ExecutionScheduler::PermitToken ExecutionScheduler::grant(
    ConsumerId consumer, uint8_t operation, uint32_t admittedMs, uint32_t nowMs)
{
    if (!available() || consumer >= ConsumerCapacity ||
        operation == EventSchedulerTypes::NoExecutionOperation)
    {
        return {};
    }

    _consumer = consumer;
    _operation = operation;
    _acquiredMs = nowMs;
    _wait.add(nowMs - admittedMs);
    return PermitToken(++_generation);
}

bool ExecutionScheduler::release(PermitToken token, uint32_t nowMs)
{
    if (_operation == EventSchedulerTypes::NoExecutionOperation || !token ||
        token._generation != _generation)
    {
        return false;
    }

    _hold.add(nowMs - _acquiredMs);
    _acquiredMs = 0;
    _consumer = EventSchedulerTypes::InvalidConsumer;
    _operation = EventSchedulerTypes::NoExecutionOperation;
    return true;
}

ExecutionScheduler::Diagnostics ExecutionScheduler::diagnostics() const
{
    Diagnostics result;
    result.completedOperations = _hold.samples;
    result.maxWaitMs = _wait.maxMs;
    result.averageWaitMs = _wait.average();
    result.maxHoldMs = _hold.maxMs;
    result.averageHoldMs = _hold.average();
    result.activeConsumer = _consumer;
    result.activeOperation = _operation;
    return result;
}

void ExecutionScheduler::Timing::add(uint32_t duration)
{
    if (duration > maxMs)
    {
        maxMs = duration;
    }
    // Cap the sample count and sum together so the average keeps its
    // denominator. UINT32_MAX uint32_t samples fit in a uint64_t sum.
    if (samples != std::numeric_limits<uint32_t>::max())
    {
        totalMs += duration;
        ++samples;
    }
}

uint32_t ExecutionScheduler::Timing::average() const
{
    return samples == 0 ? 0 : static_cast<uint32_t>(totalMs / samples);
}
