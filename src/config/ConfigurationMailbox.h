#pragma once

#include <memory>
#include <utility>
#include <ArduinoJson.h>
#include <mbedtls/platform_util.h>
#include <freertos/FreeRTOS.h>
#include "ConfigurationExchange.h"
#include "../core/OperationScheduler.h"

struct AdministratorPasswordChange
{
    uint8_t bytes[64]{};
    size_t size = 0;
    int64_t submittedUs = 0;
    ~AdministratorPasswordChange() { mbedtls_platform_zeroize(bytes, sizeof(bytes)); }
};

enum class MutationKind : uint8_t
{
    Patch,
    Restart,
    FactoryReset
};

class AsyncMutationSlot
{
public:
    static constexpr size_t PayloadCapacity = 4096;

    struct OperationId
    {
        ConfigurationBootId boot{};
        uint64_t sequence = 0;

        explicit operator bool() const { return sequence != 0; }
        bool operator==(const OperationId& other) const
        {
            return sequence == other.sequence && boot == other.boot;
        }
    };

    struct Reception
    {
        OperationId id;
        char* payload = nullptr;
    };

    struct Execution
    {
        OperationId id;
        const char* payload = nullptr;
        size_t length = 0;
        ConfigurationRevision expected{};
    };

    enum class Outcome : uint8_t { Unknown, Queued, Executing, Applied, Rejected, ResetPending, Rebooting };

    struct Status
    {
        Outcome outcome = Outcome::Unknown;
        ConfigurationUpdateResult result = ConfigurationUpdateResult::NotInitialized;
        uint32_t appliedRevision = 0;
        MutationKind kind = MutationKind::Patch;
    };

    AsyncMutationSlot() = default;
    AsyncMutationSlot(const AsyncMutationSlot&) = delete;
    AsyncMutationSlot& operator=(const AsyncMutationSlot&) = delete;

    void setBootId(const ConfigurationBootId& boot)
    {
        portENTER_CRITICAL(&_lock);
        if (_boot == ConfigurationBootId{})
            _boot = boot;
        portEXIT_CRITICAL(&_lock);
    }

    class SystemExclusion
    {
    public:
        SystemExclusion() = default;
        ~SystemExclusion() { reset(); }
        SystemExclusion(const SystemExclusion&) = delete;
        SystemExclusion& operator=(const SystemExclusion&) = delete;
        explicit operator bool() const { return _slot != nullptr; }

        bool tryReserve(AsyncMutationSlot& slot)
        {
            if (_slot)
                return _slot == &slot;
            portENTER_CRITICAL(&slot._lock);
            if (slot._state == State::Empty && !slot._systemReserved)
            {
                slot._systemReserved = true;
                _slot = &slot;
            }
            portEXIT_CRITICAL(&slot._lock);
            return _slot != nullptr;
        }

        void swap(SystemExclusion& other) { std::swap(_slot, other._slot); }

        void reset()
        {
            if (!_slot)
                return;
            auto& slot = *_slot;
            portENTER_CRITICAL(&slot._lock);
            slot._systemReserved = false;
            portEXIT_CRITICAL(&slot._lock);
            _slot = nullptr;
        }

    private:
        AsyncMutationSlot* _slot = nullptr;
    };

    // The receiver owns the writable buffer until publish() or cancelReception().
    Reception reserve(const ConfigurationRevision& expected)
    {
        Reception reception;
        portENTER_CRITICAL(&_lock);
        if (canReserve())
        {
            _id = {_boot, ++_lastSequence};
            _kind = MutationKind::Patch;
            _expected = expected;
            _state = State::Receiving;
            reception = {_id, _payload};
        }
        portEXIT_CRITICAL(&_lock);
        return reception;
    }

    bool publish(const OperationId& id, size_t length)
    {
        if (length == 0 || length > PayloadCapacity)
            return false;

        portENTER_CRITICAL(&_lock);
        const bool valid = _state == State::Receiving && _id == id;
        if (valid)
        {
            _length = length;
            _state = State::Queued;
        }
        portEXIT_CRITICAL(&_lock);
        return valid;
    }

    bool cancelReception(const OperationId& id)
    {
        portENTER_CRITICAL(&_lock);
        const bool valid = _state == State::Receiving && _id == id;
        if (valid)
            _state = State::Empty;
        portEXIT_CRITICAL(&_lock);
        return valid;
    }

    // A staged system command holds the slot but is invisible until HTTP sends its acceptance.
    OperationId stageSystem(MutationKind kind)
    {
        if (kind != MutationKind::Restart && kind != MutationKind::FactoryReset)
            return {};

        OperationId id;
        portENTER_CRITICAL(&_lock);
        if (canReserve())
        {
            id = _id = {_boot, ++_lastSequence};
            _kind = kind;
            _state = State::Staged;
        }
        portEXIT_CRITICAL(&_lock);
        return id;
    }

    // Pass false to cancel before publication, including on a failed HTTP response send.
    bool finishSystemAdmission(const OperationId& id, bool sent)
    {
        portENTER_CRITICAL(&_lock);
        const bool valid = _state == State::Staged && _id == id;
        if (valid)
            _state = sent ? State::Queued : State::Empty;
        portEXIT_CRITICAL(&_lock);
        return valid;
    }

    OperationId queued(MutationKind kind) const
    {
        portENTER_CRITICAL(&_lock);
        const auto id = _state == State::Queued && _kind == kind ? _id : OperationId{};
        portEXIT_CRITICAL(&_lock);
        return id;
    }

    OperationId queuedSystem(MutationKind& kind) const
    {
        portENTER_CRITICAL(&_lock);
        OperationId id;
        if (_state == State::Queued && _kind != MutationKind::Patch)
        {
            id = _id;
            kind = _kind;
        }
        portEXIT_CRITICAL(&_lock);
        return id;
    }

    // The owner borrows this view until complete() and parses outside the lock.
    Execution claim(const OperationId& id, MutationKind kind)
    {
        Execution execution;
        portENTER_CRITICAL(&_lock);
        if (_state == State::Queued && _id == id && _kind == kind)
        {
            _state = State::Executing;
            execution.id = _id;
            if (kind == MutationKind::Patch)
                execution = {_id, _payload, _length, _expected};
        }
        portEXIT_CRITICAL(&_lock);
        return execution;
    }

    // Finish after ending use of the payload, or reject a queued system command before execution.
    bool complete(const OperationId& id, ConfigurationUpdateResult result, uint32_t appliedRevision = 0)
    {
        const bool applied = result == ConfigurationUpdateResult::Success;
        portENTER_CRITICAL(&_lock);
        const bool patch = _kind == MutationKind::Patch;
        const bool rebooting = !patch && applied;
        const bool resetPending = _kind == MutationKind::FactoryReset &&
            result == ConfigurationUpdateResult::ResetPending;
        const bool valid = (_state == State::Executing || (_state == State::Queued && !patch && !applied)) &&
            _id == id &&
            (patch && applied) == (appliedRevision != 0);
        if (valid)
        {
            auto& terminal = patch ? _patchTerminal : _systemTerminal;
            terminal.sequence = _id.sequence;
            const auto outcome = rebooting ? Outcome::Rebooting : resetPending ? Outcome::ResetPending :
                applied ? Outcome::Applied : Outcome::Rejected;
            terminal.status = {outcome, result, appliedRevision, _kind};
            _state = rebooting ? State::Rebooting : resetPending ? State::ResetPending : State::Empty;
        }
        portEXIT_CRITICAL(&_lock);
        return valid;
    }

    Status status(const OperationId& id) const
    {
        Status result;
        if (!id)
            return result;

        portENTER_CRITICAL(&_lock);
        if (id.boot == _boot)
        {
            if (_id == id && (_state == State::Queued || _state == State::Executing))
            {
                result.kind = _kind;
                result.outcome = _state == State::Queued ? Outcome::Queued : Outcome::Executing;
            }
            else if (_patchTerminal.sequence == id.sequence)
                result = _patchTerminal.status;
            else if (_systemTerminal.sequence == id.sequence)
                result = _systemTerminal.status;
        }
        portEXIT_CRITICAL(&_lock);
        return result;
    }

    bool blocksHttpMutations() const
    {
        portENTER_CRITICAL(&_lock);
        const bool result = _state == State::Rebooting || _state == State::ResetPending ||
            (_state == State::Executing && _kind == MutationKind::FactoryReset);
        portEXIT_CRITICAL(&_lock);
        return result;
    }

private:
    enum class State : uint8_t { Empty, Receiving, Staged, Queued, Executing, ResetPending, Rebooting };

    struct Terminal
    {
        uint64_t sequence = 0;
        Status status;
    };

    // Call with _lock held.
    bool canReserve() const
    {
        return _state == State::Empty && !_systemReserved && _boot != ConfigurationBootId{} &&
            _lastSequence != UINT64_MAX;
    }

    mutable portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    char _payload[PayloadCapacity]{};
    ConfigurationBootId _boot{};
    OperationId _id;
    ConfigurationRevision _expected{};
    Terminal _patchTerminal;
    Terminal _systemTerminal;
    uint64_t _lastSequence = 0;
    size_t _length = 0;
    State _state = State::Empty;
    MutationKind _kind = MutationKind::Patch;
    bool _systemReserved = false;
};

struct ConfigurationRequest
{
    // Destroy the snapshot before releasing its permit.
    OperationScheduler::Lease permit;
    // A snapshot request starts empty. An edit becomes a snapshot on success.
    std::variant<std::monostate, ConfigurationEdit, ConfigurationSnapshot,
                  JsonDocument, AdministratorPasswordChange, DisplayNavigation, DisplayTestCommand> data;
    ConfigurationRevision expected;
    ConfigurationUpdateResult result = ConfigurationUpdateResult::NotInitialized;

    bool isDisplayCommand() const
    {
        return std::holds_alternative<DisplayNavigation>(data) ||
               std::holds_alternative<DisplayTestCommand>(data);
    }
};

class ConfigurationMailbox
{
public:
    AsyncMutationSlot asyncMutation;

    using Request = std::unique_ptr<ConfigurationRequest>;
    enum class WaitResult { Pending, Ready, Canceled, OutcomeUnknown, Invalid };

    // A zero ID means busy, suspended, or exhausted. The caller keeps its request.
    uint64_t submit(Request& request, bool* suspended = nullptr)
    {
        portENTER_CRITICAL(&_lock);
        if (suspended)
            *suspended = _suspended;
        uint64_t id = 0;
        if (!_suspended && _state == State::Empty && request && _lastId != UINT64_MAX &&
            !std::holds_alternative<ConfigurationSnapshot>(request->data))
        {
            id = ++_lastId;
            _slot = std::move(request);
            _state = State::Pending;
        }
        portEXIT_CRITICAL(&_lock);
        return id;
    }

    // The owner borrows the slot until complete(), even if the caller times out.
    ConfigurationRequest* claim(bool display = false)
    {
        portENTER_CRITICAL(&_lock);
        auto* request = !_suspended && _state == State::Pending &&
            _slot->isDisplayCommand() == display ? _slot.get() : nullptr;
        if (request)
            _state = State::Claimed;
        portEXIT_CRITICAL(&_lock);
        return request;
    }

    bool complete()
    {
        Request discarded;
        portENTER_CRITICAL(&_lock);
        const bool waiting = _state == State::Claimed;
        if (_state == State::Abandoned)
        {
            discarded = std::move(_slot);
            _state = State::Empty;
        }
        else if (_state == State::Claimed)
            _state = State::Ready;
        portEXIT_CRITICAL(&_lock);
        return waiting;
    }

    // Poll until a bounded caller deadline, then call once with timedOut=true.
    WaitResult collect(uint64_t id, Request& response, bool timedOut = false)
    {
        Request completed;
        auto result = WaitResult::Invalid;
        portENTER_CRITICAL(&_lock);
        if (_slot && id && id == _lastId)
        {
            if (_state == State::Ready || (timedOut && _state == State::Pending))
            {
                result = _state == State::Ready ? WaitResult::Ready : WaitResult::Canceled;
                completed = std::move(_slot);
                _state = State::Empty;
            }
            else if (timedOut && _state == State::Claimed)
            {
                _state = State::Abandoned;
                result = WaitResult::OutcomeUnknown;
            }
            else if (_state == State::Pending || _state == State::Claimed)
                result = WaitResult::Pending;
        }
        portEXIT_CRITICAL(&_lock);
        if (result == WaitResult::Ready)
            response = std::move(completed);
        return result;
    }

    // Call from the configuration owner before restart or factory reset.
    void suspend()
    {
        portENTER_CRITICAL(&_lock);
        _suspended = true;
        if (_state == State::Pending)
        {
            _slot->result = ConfigurationUpdateResult::ResetPending;
            _state = State::Ready;
        }
        portEXIT_CRITICAL(&_lock);
    }

    void resume()
    {
        portENTER_CRITICAL(&_lock);
        _suspended = false;
        portEXIT_CRITICAL(&_lock);
    }

private:
    enum class State { Empty, Pending, Claimed, Ready, Abandoned };
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    Request _slot;
    uint64_t _lastId = 0;
    State _state = State::Empty;
    bool _suspended = false;
};

extern ConfigurationMailbox configurationMailbox;
