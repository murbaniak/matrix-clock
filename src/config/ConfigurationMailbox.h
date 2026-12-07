#pragma once

#include <memory>
#include <ArduinoJson.h>
#include <mbedtls/platform_util.h>
#include <freertos/FreeRTOS.h>
#include "ConfigurationExchange.h"

struct AdministratorPasswordChange
{
    uint8_t bytes[64]{};
    size_t size = 0;
    int64_t submittedUs = 0;
    ~AdministratorPasswordChange() { mbedtls_platform_zeroize(bytes, sizeof(bytes)); }
};

struct ConfigurationRequest
{
    // A snapshot request starts empty. An edit becomes a snapshot on success.
    std::variant<std::monostate, ConfigurationEdit, ConfigurationSnapshot,
                 JsonDocument, AdministratorPasswordChange, DisplayNavigation, SystemOperation> data;
    ConfigurationRevision expected;
    ConfigurationUpdateResult result = ConfigurationUpdateResult::NotInitialized;
};

class ConfigurationMailbox
{
public:
    using Request = std::unique_ptr<ConfigurationRequest>;
    enum class WaitResult { Pending, Ready, Canceled, OutcomeUnknown, Invalid };
    enum class Response { Pending, Sent, Failed };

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
            std::holds_alternative<DisplayNavigation>(_slot->data) == display ? _slot.get() : nullptr;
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
                _state = result == WaitResult::Ready &&
                    completed->result == ConfigurationUpdateResult::Success &&
                    std::holds_alternative<SystemOperation>(completed->data)
                    ? State::AwaitingResponse : State::Empty;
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

    // Only a successful transport send authorizes the second owner phase.
    void finishResponse(uint64_t id, bool sent)
    {
        portENTER_CRITICAL(&_lock);
        if (_state == State::AwaitingResponse && id == _lastId)
            _state = sent ? State::ResponseSent : State::ResponseFailed;
        portEXIT_CRITICAL(&_lock);
    }

    Response takeResponse()
    {
        portENTER_CRITICAL(&_lock);
        const auto result = _state == State::ResponseSent ? Response::Sent :
            _state == State::ResponseFailed ? Response::Failed : Response::Pending;
        if (result != Response::Pending)
            _state = State::Empty;
        portEXIT_CRITICAL(&_lock);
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
    enum class State { Empty, Pending, Claimed, Ready, Abandoned, AwaitingResponse, ResponseSent, ResponseFailed };
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    Request _slot;
    uint64_t _lastId = 0;
    State _state = State::Empty;
    bool _suspended = false;
};

extern ConfigurationMailbox configurationMailbox;
