#pragma once

#include <utility>

#include "EventSchedulerTypes.h"

class EventScheduler;

// Contexts and pointers returned by get<T>() are valid only during the
// callback. The scheduler owns the surrounding handover and cleanup.
class NotificationContext
{
public:
    NotificationContext(const NotificationContext&) = delete;
    NotificationContext& operator=(const NotificationContext&) = delete;
    NotificationContext(NotificationContext&&) = delete;
    NotificationContext& operator=(NotificationContext&&) = delete;

    EventSchedulerTypes::TopicId topic() const noexcept { return _topic; }

    template<class T>
    const T* get() const noexcept { return _lease.get<T>(); }

private:
    friend class EventScheduler;
    NotificationContext(EventSchedulerTypes::TopicId topic, PayloadManager::UntypedReadLease&& lease) noexcept
        : _lease(std::move(lease)), _topic(topic) {}

    PayloadManager::UntypedReadLease _lease;
    EventSchedulerTypes::TopicId _topic;
};

class ResponseContext
{
public:
    ResponseContext(const ResponseContext&) = delete;
    ResponseContext& operator=(const ResponseContext&) = delete;
    ResponseContext(ResponseContext&&) = delete;
    ResponseContext& operator=(ResponseContext&&) = delete;

    EventSchedulerTypes::TopicId topic() const noexcept { return _topic; }
    EventSchedulerTypes::CorrelationId correlationId() const noexcept { return _correlationId; }
    EventSchedulerTypes::CompletionStatus status() const noexcept { return _status; }

    // Returns nullptr for a status-only response or a type mismatch.
    template<class T>
    const T* get() const noexcept { return _lease.get<T>(); }

private:
    friend class EventScheduler;
    ResponseContext(EventSchedulerTypes::TopicId topic,
                    EventSchedulerTypes::CorrelationId correlationId,
                    EventSchedulerTypes::CompletionStatus status,
                    PayloadManager::UntypedReadLease&& lease = {}) noexcept
        : _correlationId(correlationId), _lease(std::move(lease)), _topic(topic), _status(status) {}

    EventSchedulerTypes::CorrelationId _correlationId;
    PayloadManager::UntypedReadLease _lease;
    EventSchedulerTypes::TopicId _topic;
    EventSchedulerTypes::CompletionStatus _status;
};

class RequestContext
{
public:
    RequestContext(const RequestContext&) = delete;
    RequestContext& operator=(const RequestContext&) = delete;
    RequestContext(RequestContext&&) = delete;
    RequestContext& operator=(RequestContext&&) = delete;

    EventSchedulerTypes::TopicId topic() const noexcept { return _topic; }
    EventSchedulerTypes::CorrelationId correlationId() const noexcept { return _correlationId; }

    template<class T>
    const T* get() const noexcept { return _lease.get<T>(); }

    template<class T, class... Args>
    bool complete(EventSchedulerTypes::CompletionStatus status, Args&&... args) noexcept
    {
        if (_completed || _storage != Storage::Reserved)
        {
            return false;
        }

        _storage = Storage::Constructing;
        _constructionResult = _manager.construct<T>(_responsePayload, _responseOwner, std::forward<Args>(args)...);
        switch (_constructionResult)
        {
            case PayloadManager::Result::Ok:
                _storage = Storage::Constructed;
                _status = status;
                _completed = true;
                return true;
            case PayloadManager::Result::WrongType:
                _storage = Storage::Reserved;
                break;
            case PayloadManager::Result::ConstructionFailed:
            case PayloadManager::Result::InvalidHandle:
                _storage = Storage::Unavailable;
                break;
            default:
                _storage = Storage::Uncertain;
                break;
        }
        return false;
    }

    bool complete(EventSchedulerTypes::CompletionStatus status) noexcept
    {
        if (_completed || _storage == Storage::Constructing)
        {
            return false;
        }
        _status = status;
        _completed = true;
        return true;
    }

private:
    friend class EventScheduler;

    enum class Storage : uint8_t
    {
        None,
        Reserved,
        Constructing,
        Constructed,
        Unavailable, // The manager reclaimed the reservation or rejected its handle.
        Uncertain    // The scheduler must reconcile an unexpected construction result.
    };

    RequestContext(EventSchedulerTypes::TopicId topic,
                   EventSchedulerTypes::CorrelationId correlationId,
                   PayloadManager::UntypedReadLease&& lease,
                   PayloadManager& manager, EventSchedulerTypes::PayloadHandle responsePayload,
                   PayloadManager::Owner responseOwner) noexcept
        : _correlationId(correlationId), _lease(std::move(lease)), _manager(manager),
          _responsePayload(responsePayload), _topic(topic), _responseOwner(responseOwner),
          _storage(responsePayload ? Storage::Reserved : Storage::None) {}

    EventSchedulerTypes::CorrelationId _correlationId;
    PayloadManager::UntypedReadLease _lease;
    PayloadManager& _manager;
    EventSchedulerTypes::PayloadHandle _responsePayload;
    EventSchedulerTypes::TopicId _topic;
    PayloadManager::Owner _responseOwner;
    Storage _storage;
    PayloadManager::Result _constructionResult = PayloadManager::Result::Count; // No attempt yet.
    EventSchedulerTypes::CompletionStatus _status = EventSchedulerTypes::CompletionStatus::InternalError;
    bool _completed = false;
};
