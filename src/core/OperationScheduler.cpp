#include "OperationScheduler.h"
#include <esp_timer.h>
#include <algorithm>
#include <utility>

namespace
{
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

OperationScheduler::IntentToken OperationScheduler::request(
    Producer producer, Operation operation, Priority priority, uint32_t nowMs)
{
    if (producer > Producer::HTTP || operation > Operation::RestRead ||
        priority > Priority::Low)
        return {};

    const CriticalGuard guard(_lock);
    if (_status.pendingCount == PendingCapacity || _lastGeneration == UINT64_MAX ||
        (_status.active.generation && _status.active.producer == producer))
        return {};

    for (uint8_t i = 0; i < _status.pendingCount; ++i)
    {
        if (_pending[i].producer == producer)
            return {};
    }

    const uint8_t index = _status.pendingCount++;
    _pending[index] = {++_lastGeneration, nowMs, producer, operation, priority, 0};
    if (_status.active.generation || nextPending() != index)
        ++_status.deferred;
    return {_lastGeneration, producer};
}

OperationScheduler::PermitToken OperationScheduler::tryAcquire(IntentToken intent, uint32_t nowMs)
{
    const CriticalGuard guard(_lock);
    if (!intent.generation || _status.active.generation || !_status.pendingCount)
        return {};

    const uint8_t index = nextPending();
    const auto& selected = _pending[index];
    if (selected.generation != intent.generation || selected.producer != intent.producer)
        return {};

    const uint32_t waitMs = nowMs - selected.requestedMs;
    _totalWaitMs += std::min<uint64_t>(waitMs, UINT64_MAX - _totalWaitMs);
    if (waitMs > _status.maximumWaitMs)
        _status.maximumWaitMs = waitMs;
    _status.active = {selected.generation, selected.producer};
    _status.activeOperation = selected.operation;
    _acquiredMs = nowMs;
    for (uint8_t i = 0; i < _status.pendingCount; ++i)
    {
        if (i != index && _pending[i].bypasses < BypassLimit)
            ++_pending[i].bypasses;
    }
    removePending(index);
    return _status.active;
}

bool OperationScheduler::cancel(IntentToken intent)
{
    const CriticalGuard guard(_lock);
    if (!intent.generation)
        return false;

    for (uint8_t i = 0; i < _status.pendingCount; ++i)
    {
        if (_pending[i].generation == intent.generation && _pending[i].producer == intent.producer)
        {
            removePending(i);
            ++_status.cancelled;
            return true;
        }
    }
    return false;
}

bool OperationScheduler::release(PermitToken permit, uint32_t nowMs)
{
    const CriticalGuard guard(_lock);
    if (!permit.generation || permit.generation != _status.active.generation ||
        permit.producer != _status.active.producer)
        return false;

    const uint32_t holdMs = nowMs - _acquiredMs;
    _totalHoldMs += std::min<uint64_t>(holdMs, UINT64_MAX - _totalHoldMs);
    if (holdMs > _status.maximumHoldMs)
        _status.maximumHoldMs = holdMs;
    _status.active = {};
    ++_status.completed;
    return true;
}

OperationScheduler::Status OperationScheduler::status() const
{
    Status snapshot;
    uint64_t totalWaitMs;
    uint64_t totalHoldMs;
    {
        const CriticalGuard guard(_lock);
        static_cast<StatusState&>(snapshot) = _status;
        totalWaitMs = _totalWaitMs;
        totalHoldMs = _totalHoldMs;
    }

    // An active lease already contributed wait time but has not completed yet.
    uint64_t acquired = snapshot.completed;
    if (snapshot.active.generation && acquired != UINT64_MAX)
        ++acquired;
    if (acquired)
        snapshot.averageWaitMs = static_cast<uint32_t>(totalWaitMs / acquired);
    if (snapshot.completed)
        snapshot.averageHoldMs = static_cast<uint32_t>(totalHoldMs / snapshot.completed);
    return snapshot;
}

uint8_t OperationScheduler::nextPending() const
{
    uint8_t best = 0;
    for (uint8_t i = 0; i < _status.pendingCount; ++i)
    {
        if (_pending[i].bypasses == BypassLimit)
            return i;
        if (_pending[i].priority < _pending[best].priority)
            best = i;
    }
    return best;
}

void OperationScheduler::removePending(uint8_t index)
{
    --_status.pendingCount;
    for (uint8_t i = index; i < _status.pendingCount; ++i)
        _pending[i] = _pending[i + 1];
}

static_assert(sizeof(OperationScheduler) < 512, "OperationScheduler exceeds its static RAM budget");

uint32_t OperationScheduler::nowMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

OperationScheduler::Lease::Lease(OperationScheduler& scheduler, PermitToken permit)
    : _scheduler(&scheduler), _permit(permit)
{
}

OperationScheduler::Lease::~Lease()
{
    reset();
}

void OperationScheduler::Lease::swap(Lease& other)
{
    std::swap(_scheduler, other._scheduler);
    std::swap(_permit, other._permit);
}

void OperationScheduler::Lease::reset()
{
    if (_permit.generation)
        _scheduler->release(_permit, OperationScheduler::nowMs());
    _permit = {};
    _scheduler = nullptr;
}
