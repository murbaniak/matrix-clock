#include "EventScheduler.h"
#include "DeliveryContexts.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

#if defined(ESP_PLATFORM)
#include <esp_timer.h>
#else
#include <chrono>
#endif

namespace
{
uint32_t admissionMilliseconds()
{
#if defined(ESP_PLATFORM)
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
#else
    const auto elapsed = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
#endif
}

void reportPayloadFailure(const char* operation, PayloadManager::Result result)
{
    std::fprintf(stderr, "[EventScheduler] %s failed (%u)\n", operation, unsigned(result));
}

void incrementSaturating(uint32_t& value)
{
    if (value != std::numeric_limits<uint32_t>::max())
    {
        ++value;
    }
}

[[noreturn]] void failInvariant(const char* reason)
{
    // Called outside the scheduler lock. Abort remains active in release builds.
    std::fprintf(stderr, "[EventScheduler] fatal invariant: %s\n", reason);
    std::abort();
}
}

EventScheduler::EventScheduler(PayloadManager& payloadManager)
    : _payloadManager(payloadManager), _queue(_deliveryOrder, _generation)
{
}

bool EventScheduler::validTopic(TopicId topic)
{
    return topic != EventSchedulerTypes::InvalidTopic && topic < SchedulerEventDispatcher::TopicSlots;
}

bool EventScheduler::validPriority(QueuePriority priority)
{
    return priority <= QueuePriority::High;
}

bool EventScheduler::isNotification(TopicKind kind)
{
    return kind == TopicKind::Notification || kind == TopicKind::ReplaceableNotification;
}

bool EventScheduler::isRequest(TopicKind kind)
{
    return kind == TopicKind::Request || modeFor(kind) != LifecycleMode::None;
}

EventScheduler::LifecycleMode EventScheduler::modeFor(TopicKind kind)
{
    if (kind == TopicKind::RestartRequest)
    {
        return LifecycleMode::Restart;
    }
    return kind == TopicKind::FactoryResetRequest ? LifecycleMode::FactoryReset : LifecycleMode::None;
}

EventScheduler::ConsumerId EventScheduler::registerConsumer(SchedulerEventListener& listener, TaskHandle_t task)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    return _dispatcher.registerConsumer(listener, task);
}

bool EventScheduler::subscribeNotification(ConsumerId consumer, TopicId topic)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (!validTopic(topic) || _dispatcher.requestConsumer(topic) != EventSchedulerTypes::InvalidConsumer)
    {
        return false;
    }
    const auto kind = _policies[topic].kind;
    return (kind == TopicKind::Unregistered || isNotification(kind)) &&
           _dispatcher.subscribeNotification(topic, consumer);
}

bool EventScheduler::registerRequestConsumer(ConsumerId consumer, TopicId topic)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (!validTopic(topic) || _dispatcher.notificationSubscribers(topic) != 0)
    {
        return false;
    }
    const auto kind = _policies[topic].kind;
    return (kind == TopicKind::Unregistered || isRequest(kind)) &&
           _dispatcher.registerRequestConsumer(topic, consumer);
}

bool EventScheduler::registerNotificationPolicy(TopicId topic, const NotificationPolicy& policy)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (_dispatcher.registrationFrozen() || !validTopic(topic) || !validPriority(policy.priority) ||
        _dispatcher.requestConsumer(topic) != EventSchedulerTypes::InvalidConsumer)
    {
        return false;
    }

    auto& registered = _policies[topic];
    const auto kind = policy.replacePending ? TopicKind::ReplaceableNotification : TopicKind::Notification;
    if (registered.kind != TopicKind::Unregistered)
    {
        return registered.kind == kind && registered.priority == policy.priority;
    }
    registered.kind = kind;
    registered.priority = policy.priority;
    return true;
}

bool EventScheduler::registerRequestPolicy(TopicId topic, const RequestPolicy& policy)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (_dispatcher.registrationFrozen() || !validTopic(topic) || !validPriority(policy.priority) ||
        !validTopic(policy.responseTopic) || topic == policy.responseTopic ||
        _dispatcher.notificationSubscribers(topic) != 0)
    {
        return false;
    }

    auto& registered = _policies[topic];
    TopicKind kind = TopicKind::Request;
    switch (policy.lifecycle)
    {
        case LifecycleMode::None: break;
        case LifecycleMode::Restart: kind = TopicKind::RestartRequest; break;
        case LifecycleMode::FactoryReset: kind = TopicKind::FactoryResetRequest; break;
        default: return false;
    }
    if (registered.kind != TopicKind::Unregistered)
    {
        return registered.kind == kind && registered.priority == policy.priority &&
               registered.responseTopic == policy.responseTopic &&
               registered.executionOperation == policy.executionOperation;
    }

    auto& response = _policies[policy.responseTopic];
    if ((response.kind != TopicKind::Unregistered && response.kind != TopicKind::Response) ||
        _dispatcher.notificationSubscribers(policy.responseTopic) != 0 ||
        _dispatcher.requestConsumer(policy.responseTopic) != EventSchedulerTypes::InvalidConsumer)
    {
        return false;
    }

    registered.kind = kind;
    registered.priority = policy.priority;
    registered.responseTopic = policy.responseTopic;
    registered.executionOperation = policy.executionOperation;
    response.kind = TopicKind::Response;
    return true;
}

bool EventScheduler::routingMatchesPolicies() const
{
    for (TopicId topic = 1; topic < SchedulerEventDispatcher::TopicSlots; ++topic)
    {
        const auto& policy = _policies[topic];
        const auto notificationMask = _dispatcher.notificationSubscribers(topic);
        const auto requestConsumer = _dispatcher.requestConsumer(topic);
        if (isRequest(policy.kind))
        {
            if (notificationMask != 0 || !_dispatcher.consumer(requestConsumer) ||
                !validTopic(policy.responseTopic) || _policies[policy.responseTopic].kind != TopicKind::Response)
            {
                return false;
            }
        }
        else if (requestConsumer != EventSchedulerTypes::InvalidConsumer ||
                 (!isNotification(policy.kind) && notificationMask != 0))
        {
            return false;
        }
    }
    return true;
}

bool EventScheduler::freezeRegistration()
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (_dispatcher.registrationFrozen())
    {
        return true;
    }
    if (!routingMatchesPolicies())
    {
        return false;
    }
    _dispatcher.freezeRegistration();
    return true;
}

bool EventScheduler::registrationFrozen() const
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    return _dispatcher.registrationFrozen();
}

bool EventScheduler::hasPendingNotification(ConsumerId consumer, TopicId topic) const
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (!_dispatcher.registrationFrozen() || !validTopic(topic) || !_dispatcher.consumer(consumer))
    {
        return false;
    }

    const uint16_t subscriber = _dispatcher.subscriberBit(consumer);
    if ((_dispatcher.notificationSubscribers(topic) & subscriber) == 0)
    {
        return false;
    }

    for (size_t slot = 0; slot < SchedulerEventQueue::Capacity; ++slot)
    {
        QueueEntry entry;
        if (_queue.inspect(slot, entry) && entry.type() == QueueEventType::Notification &&
            entry.topic == topic && (entry.pendingSubscribers & subscriber) != 0)
        {
            return true;
        }
    }
    return false;
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
bool EventScheduler::prepareDelivery(ConsumerId consumer, TaskHandle_t task, DeliveryActivity& activity,
                                     PreparedDelivery& prepared)
{
    CandidateHandover handover;
    bool response = false;
    bool isRequest = false;
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        const auto* caller = _dispatcher.consumer(consumer);
        if (!_dispatcher.registrationFrozen() || !task || !caller || caller->task != task)
        {
            return false;
        }

        const auto consumers = consumerMaskLocked();
        const bool permitAvailable = _execution.available();
        const auto winner = selectCandidateLocked(consumers, permitAvailable);
        if (!winner.consumers || (winner.queueId && winner.type == QueueEventType::ExecutionIntent))
        {
            return false;
        }
        response = !winner.queueId;
        isRequest = !response && winner.type == QueueEventType::Request;
        prepared.topic = winner.topic;
        if (isRequest && !captureRequestLocked(winner.queueId, prepared.request))
        {
            lock.unlock();
            failInvariant("selected request has no matching response reservation");
        }
        if (response)
        {
            const auto& record = _responses[winner.identifier - ResponseRecord::DeliveryOrderOffset];
            prepared.topic = record.topic;
            prepared.responseCorrelation = record.correlationId;
            prepared.responseStatus = record.status;
        }
        if (!beginHandoverLocked(task, winner, consumers, permitAvailable, handover))
        {
            return false;
        }
        activity.lifecycle = lifecycleCandidate(handover.identifier);
        if (activity.lifecycle)
        {
            ++_activeLifecycle;
        }
        else
        {
            if (_activeOrdinary == UINT16_MAX)
            {
                lock.unlock();
                failInvariant("ordinary delivery activity counter exhausted");
            }
            ++_activeOrdinary;
        }
        activity.active = true;
        prepared.listener = _dispatcher.consumer(handover.consumer)->listener;
    }

    const auto claimedPayload = handover.payload;
    const auto read = response && !claimedPayload ? PayloadManager::Result::Ok :
                      _payloadManager.read(claimedPayload, prepared.lease);
    const bool acquired = read == PayloadManager::Result::Ok;
    const bool needsPermit = isRequest && prepared.request.operation != EventSchedulerTypes::NoExecutionOperation;
    const auto nowMs = needsPermit ? admissionMilliseconds() : 0;
    SchedulerEventQueue::Delivery delivery;
    WakeTargets wake;
    bool confirmed = false;
    bool aborted = true;
    bool invalidHandover = false;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        const auto identifier = handover.identifier;
        const auto recipient = handover.consumer;
        invalidHandover = isRequest && !requestResponseLocked(prepared.request);
        const bool lifecycleBlocked = !response && (activity.lifecycle ? _lifecycleRecovering :
                                      _lifecycleState == LifecycleState::Cancelling);
        if (acquired && !invalidHandover && !lifecycleBlocked && (!needsPermit || _execution.available()))
        {
            confirmed = finishHandoverLocked(handover, true, delivery);
            invalidHandover = !confirmed;
        }
        if (confirmed)
        {
            if (needsPermit)
            {
            prepared.permit = _execution.grant(recipient, prepared.request.operation,
                                               prepared.request.admittedMs, nowMs);
            }
            countBypassesLocked(handover);
            collectWakeTargetsLocked(wake, task);
        }
        else
        {
            aborted = finishHandoverLocked(handover, false, delivery);
            if (aborted)
            {
                collectWakeTargetsLocked(wake, nullptr, identifier);
            }
        }
    }
    if (!aborted)
    {
        failInvariant("delivery handover could not be aborted");
    }
    if (invalidHandover)
    {
        failInvariant("delivery handover lost its reserved metadata");
    }
    if (!acquired && read != PayloadManager::Result::ReaderLimit)
    {
        reportPayloadFailure("delivery payload acquisition", read);
        failInvariant("queued delivery could not read its owned payload");
    }
    if (confirmed && needsPermit && !prepared.permit)
    {
        failInvariant("confirmed request could not acquire its execution permit");
    }
    wake.notify();
    if (!confirmed)
    {
        if (prepared.lease)
        {
            prepared.lease.reset();
            reconsiderWakeTargets();
        }
        else if (read == PayloadManager::Result::ReaderLimit)
        {
            // A reader may have departed while the claim hid this entry
            // from arbitration. Check once after making it visible again.
            // If still saturated, a subsequent reader release supplies
            // the next wake.
            if (_payloadManager.read(claimedPayload, prepared.lease) == PayloadManager::Result::Ok)
            {
                prepared.lease.reset();
                reconsiderWakeTargets();
            }
        }
        return false;
    }

    if (isRequest)
    {
        prepared.kind = PreparedDelivery::Kind::Request;
    }
    else if (response)
    {
        prepared.kind = PreparedDelivery::Kind::Response;
    }
    if (isRequest || delivery.removed)
    {
        prepared.ownedPayload = delivery.payload;
    }
    return true;
}

size_t EventScheduler::dispatchPending(ConsumerId consumer)
{
    const auto task = xTaskGetCurrentTaskHandle();
    size_t delivered = 0;
    for (;;)
    {
        // Destroy the prepared lease before completing delivery activity.
        DeliveryActivity activity(*this);
        PreparedDelivery prepared;
        if (!prepareDelivery(consumer, task, activity, prepared))
        {
            break;
        }

        if (prepared.kind == PreparedDelivery::Kind::Request)
        {
            const bool invoke = prepared.request.operation == EventSchedulerTypes::NoExecutionOperation ||
                                static_cast<bool>(prepared.permit);
            const bool completed = completeRequest(*prepared.listener, prepared.topic, prepared.request,
                                                   prepared.ownedPayload, std::move(prepared.lease),
                                                   prepared.permit, invoke);
            delivered += invoke;
            if (!completed)
            {
                break;
            }
        }
        else
        {
            const bool heldLease = static_cast<bool>(prepared.lease);
            if (prepared.ownedPayload)
            {
                releaseDeliveryPayload(prepared.ownedPayload);
            }
            if (prepared.kind == PreparedDelivery::Kind::Response)
            {
                ResponseContext context(prepared.topic, prepared.responseCorrelation, prepared.responseStatus,
                                        std::move(prepared.lease));
                prepared.listener->onResponse(context);
            }
            else
            {
                const NotificationContext context(prepared.topic, std::move(prepared.lease));
                prepared.listener->onNotification(context);
            }
            ++delivered;
            if (heldLease)
            {
                // Releasing a reader can unblock another task whose handover
                // hit the reader limit while this callback held its lease.
                reconsiderWakeTargets(task);
            }
        }
    }
    return delivered;
}

SchedulerEventQueue::EntryId EventScheduler::replacementFor(TopicId topic) const
{
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        const auto slot = _deliveryOrder.at(position);
        QueueEntry candidate;
        const auto id = _queue.inspect(slot, candidate);
        if (id && candidate.topic == topic && candidate.type() == QueueEventType::Notification &&
            candidate.has(QueueEntryFlag::Replaceable) && !candidate.has(QueueEntryFlag::Lifecycle) &&
            !candidate.has(QueueEntryFlag::DeliveryStarted) && !candidate.has(QueueEntryFlag::HandoverPending))
        {
            return id;
        }
    }
    return {};
}

EventScheduler::AdmissionResult EventScheduler::queueAdmissionResult(SchedulerEventQueue::Result result)
{
    switch (result)
    {
        case SchedulerEventQueue::Result::Ok: return AdmissionResult::Accepted;
        case SchedulerEventQueue::Result::Full: return AdmissionResult::QueueFull;
        case SchedulerEventQueue::Result::InvalidEvent: return AdmissionResult::InvalidPolicy;
        case SchedulerEventQueue::Result::GenerationExhausted: return AdmissionResult::GenerationExhausted;
        default: return AdmissionResult::NotReady;
    }
}

EventScheduler::AdmissionResult EventScheduler::prepareNotification(TopicId topic, NotificationAdmission& admission)
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    if (!_dispatcher.registrationFrozen())
    {
        return AdmissionResult::NotReady;
    }
    if (_lifecycleState != LifecycleState::Running)
    {
        return AdmissionResult::LifecycleBlocked;
    }
    if (!validTopic(topic))
    {
        return AdmissionResult::InvalidTopic;
    }
    const auto& policy = _policies[topic];
    if (!isNotification(policy.kind))
    {
        return AdmissionResult::InvalidPolicy;
    }

    admission.entry.pendingSubscribers = _dispatcher.notificationSubscribers(topic);
    if (admission.entry.pendingSubscribers == 0)
    {
        return AdmissionResult::NoSubscribers;
    }
    if (_stagedOrdinary == UINT16_MAX)
    {
        return AdmissionResult::NotReady;
    }
    admission.entry.topic = topic;
    admission.entry.priority = policy.priority;
    admission.entry.replaceable = policy.kind == TopicKind::ReplaceableNotification;
    if (admission.entry.replaceable)
    {
        admission.replacement = replacementFor(topic);
        if (admission.replacement)
        {
            ++_stagedOrdinary;
            return AdmissionResult::Accepted;
        }
    }
    if (!hasGenerationCapacityLocked(1))
    {
        return AdmissionResult::GenerationExhausted;
    }
    const auto reserved = _queue.reserve(SchedulerEventQueue::AdmissionClass::Ordinary, admission.reservation);
    if (reserved == SchedulerEventQueue::Result::Ok ||
        (reserved == SchedulerEventQueue::Result::Full && evictionCandidateLocked(policy.priority)))
    {
        // Evict only after payload staging succeeds and a commit is possible.
        ++_stagedOrdinary;
        return AdmissionResult::Accepted;
    }
    return queueAdmissionResult(reserved);
}

void EventScheduler::rollbackNotification(const NotificationAdmission& admission)
{
    if (admission.reservation)
    {
        bool rolledBack;
        {
            const std::lock_guard<MetadataMutex> lock(_metadataMutex);
            rolledBack = _queue.rollback(admission.reservation) == SchedulerEventQueue::Result::Ok;
        }
        if (!rolledBack)
        {
            failInvariant("notification queue reservation could not be rolled back");
        }
    }
}

EventScheduler::AdmissionResult EventScheduler::commitNotification(NotificationAdmission& admission)
{
    using Queue = SchedulerEventQueue;
    admission.entry.admittedMs = admissionMilliseconds();
    PayloadHandle displaced;
    WakeTargets wake;
    Eviction eviction;
    auto result = Queue::Result::Ok;
    bool rolledBack = true;
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        if (_lifecycleState != LifecycleState::Running)
        {
            if (admission.reservation && _queue.rollback(admission.reservation) != Queue::Result::Ok)
            {
                lock.unlock();
                failInvariant("blocked notification reservation could not be rolled back");
            }
            return AdmissionResult::LifecycleBlocked;
        }
        const auto replacement = admission.entry.replaceable
            ? replacementFor(admission.entry.topic) : Queue::EntryId{};
        if (replacement)
        {
            result = hasGenerationCapacityLocked(1)
                ? _queue.replace(replacement, admission.entry, displaced) : Queue::Result::GenerationExhausted;
            if (admission.reservation)
            {
                rolledBack = _queue.rollback(admission.reservation) == Queue::Result::Ok;
                admission.reservation = {};
            }
        }
        else
        {
            if (!admission.reservation)
            {
                result = reserveWithEvictionLocked(admission.entry.priority, admission.reservation, eviction);
            }
            if (result == Queue::Result::Ok)
            {
                result = _queue.commit(admission.reservation, admission.entry);
                if (result != Queue::Result::Ok)
                {
                    rolledBack = _queue.rollback(admission.reservation) == Queue::Result::Ok;
                    eviction.invariantFailure = eviction.removed;
                }
            }
        }
        if (result == Queue::Result::Ok && rolledBack)
        {
            collectWakeTargetsLocked(wake);
        }
    }
    if (!rolledBack || eviction.invariantFailure)
    {
        failInvariant("notification admission could not preserve queue state");
    }
    wake.notify();
    releaseDeliveryPayload(displaced);
    releaseDeliveryPayload(eviction.payload);
    return queueAdmissionResult(result);
}

EventScheduler::AdmissionResult EventScheduler::payloadReservationResult(PayloadManager::Result result)
{
    return result == PayloadManager::Result::DescriptorsExhausted ||
           result == PayloadManager::Result::AllocationFailed
        ? AdmissionResult::PayloadCapacityExhausted : AdmissionResult::NotReady;
}

EventScheduler::AdmissionResult EventScheduler::prepareRequest(
    ConsumerId requester, TopicId topic, RequestAdmission& admission)
{
    std::unique_lock<MetadataMutex> lock(_metadataMutex);
    if (!_dispatcher.registrationFrozen())
    {
        return AdmissionResult::NotReady;
    }
    if (_lifecycleState != LifecycleState::Running)
    {
        return AdmissionResult::LifecycleBlocked;
    }
    if (!_dispatcher.consumer(requester))
    {
        return AdmissionResult::InvalidConsumer;
    }
    if (!validTopic(topic))
    {
        return AdmissionResult::InvalidTopic;
    }
    const auto& policy = _policies[topic];
    const auto* consumer = _dispatcher.consumer(_dispatcher.requestConsumer(topic));
    if (!isRequest(policy.kind) || !consumer || !validTopic(policy.responseTopic) ||
        _policies[policy.responseTopic].kind != TopicKind::Response)
    {
        return AdmissionResult::InvalidPolicy;
    }

    constexpr auto maximum = std::numeric_limits<uint64_t>::max();
    // The queue slot, Reserved record and eventual Ready record each need a generation.
    if (_lastCorrelation == maximum || !hasGenerationCapacityLocked(3))
    {
        return AdmissionResult::GenerationExhausted;
    }

    using Queue = SchedulerEventQueue;
    const bool lifecycle = modeFor(policy.kind) != LifecycleMode::None;
    if (lifecycle && _queue.diagnostics().lifecycleReservations != 0)
    {
        return AdmissionResult::LifecycleBlocked;
    }
    if (!lifecycle && _stagedOrdinary == UINT16_MAX)
    {
        return AdmissionResult::NotReady;
    }
    const auto capacity = lifecycle ? Queue::AdmissionClass::Lifecycle : Queue::AdmissionClass::Ordinary;
    const auto queued = _queue.reserve(capacity, admission.reservation);
    if (queued != Queue::Result::Ok &&
        (queued != Queue::Result::Full || lifecycle || !evictionCandidateLocked(policy.priority)))
    {
        return queueAdmissionResult(queued);
    }

    const uint8_t first = lifecycle ? ResponseRecord::LifecycleIndex : 0;
    const uint8_t end = lifecycle ? ResponseRecord::Capacity : ResponseRecord::OrdinaryCapacity;
    for (uint8_t index = first; index < end; ++index)
    {
        auto& response = _responses[index];
        if (response.state != EventSchedulerTypes::ResponseState::Free)
        {
            continue;
        }

        admission.entry.topic = topic;
        admission.entry.type = QueueEventType::Request;
        admission.entry.priority = policy.priority;
        admission.entry.responseIndex = index;
        admission.capacity = lifecycle ? PayloadCapacity::Lifecycle : PayloadCapacity::Ordinary;
        admission.correlationId = ++_lastCorrelation;
        admission.responseGeneration = ++_generation;

        response.correlationId = admission.correlationId;
        response.generation = admission.responseGeneration;
        response.requester = requester;
        response.topic = policy.responseTopic;
        response.priority = policy.priority;
        response.state = EventSchedulerTypes::ResponseState::Reserved;
        if (!lifecycle)
        {
            ++_stagedOrdinary;
        }
        return AdmissionResult::Accepted;
    }

    if (admission.reservation && _queue.rollback(admission.reservation) != Queue::Result::Ok)
    {
        lock.unlock();
        failInvariant("request queue reservation could not be rolled back");
    }
    return AdmissionResult::ResponseCapacityExhausted;
}

ResponseRecord* EventScheduler::reservedResponse(const RequestAdmission& admission)
{
    const auto index = admission.entry.responseIndex;
    if (index >= ResponseRecord::Capacity)
    {
        return nullptr;
    }
    auto& response = _responses[index];
    return response.state == EventSchedulerTypes::ResponseState::Reserved &&
           response.generation == admission.responseGeneration &&
           response.correlationId == admission.correlationId ? &response : nullptr;
}

bool EventScheduler::rollbackRequestLocked(const RequestAdmission& admission)
{
    if (admission.reservation && _queue.rollback(admission.reservation) != SchedulerEventQueue::Result::Ok)
    {
        return false;
    }
    auto* response = reservedResponse(admission);
    if (!response || response->payload)
    {
        return false;
    }
    *response = ResponseRecord{};
    return true;
}

void EventScheduler::rollbackRequest(const RequestAdmission& admission)
{
    bool rolledBack;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        rolledBack = rollbackRequestLocked(admission);
    }
    if (!rolledBack)
    {
        failInvariant("request admission reservations could not be rolled back");
    }
}

EventScheduler::AdmissionResult EventScheduler::commitRequest(RequestAdmission& admission, PayloadHandle responsePayload)
{
    using Queue = SchedulerEventQueue;
    admission.entry.admittedMs = admissionMilliseconds();
    WakeTargets wake;
    Eviction eviction;
    auto result = Queue::Result::Ok;
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        auto* response = reservedResponse(admission);
        if (!response || response->payload || !responsePayload)
        {
            lock.unlock();
            failInvariant("request admission lost its reserved response");
        }
        if (_lifecycleState != LifecycleState::Running)
        {
            if (!rollbackRequestLocked(admission))
            {
                lock.unlock();
                failInvariant("blocked request reservations could not be rolled back");
            }
            return AdmissionResult::LifecycleBlocked;
        }

        if (!admission.reservation)
        {
            result = reserveWithEvictionLocked(admission.entry.priority, admission.reservation, eviction);
        }
        if (result == Queue::Result::Ok)
        {
            response->payload = responsePayload;
            result = _queue.commit(admission.reservation, admission.entry);
        }
        if (result != Queue::Result::Ok)
        {
            response->payload = {};
            if (eviction.invariantFailure || eviction.removed || !rollbackRequestLocked(admission))
            {
                lock.unlock();
                failInvariant("request admission could not preserve queue and response state");
            }
        }
        else
        {
            if (admission.capacity == PayloadCapacity::Lifecycle)
            {
                _lifecycleMode = modeFor(_policies[admission.entry.topic].kind);
                _lifecycleCorrelation = admission.correlationId;
                _lifecycleState = _lifecycleMode == LifecycleMode::Restart
                    ? LifecycleState::Draining : LifecycleState::Cancelling;
            }
            collectWakeTargetsLocked(wake);
        }
    }

    wake.notify();
    releaseDeliveryPayload(eviction.payload);
    if (result == Queue::Result::Ok && admission.capacity == PayloadCapacity::Lifecycle)
    {
        progressLifecycle();
    }
    return queueAdmissionResult(result);
}

uint16_t EventScheduler::consumerMaskLocked(TaskHandle_t task) const
{
    uint16_t mask = 0;
    for (ConsumerId index = 0; index < SchedulerEventDispatcher::MaxConsumers; ++index)
    {
        const auto* consumer = _dispatcher.consumer(index);
        if (!consumer)
        {
            break;
        }
        if (!task || consumer->task == task)
        {
            mask |= _dispatcher.subscriberBit(index);
        }
    }
    return mask;
}

EventScheduler::Candidate EventScheduler::candidateLocked(
    uint8_t identifier, uint16_t consumers, bool permitAvailable) const
{
    Candidate candidate;
    if (identifier < SchedulerEventQueue::Capacity)
    {
        if (lifecycleCandidate(identifier) ?
            (_lifecycleState != LifecycleState::Quiescent || _lifecycleRecovering) :
            _lifecycleState == LifecycleState::Cancelling)
        {
            return {};
        }
        QueueEntry entry;
        candidate.queueId = _queue.inspect(identifier, entry);
        if (!candidate.queueId || !SchedulerEventQueue::dispatchable(entry))
        {
            return {};
        }

        switch (entry.type())
        {
            case QueueEventType::Notification:
                candidate.consumers = entry.pendingSubscribers & consumers;
                break;
            case QueueEventType::Request:
                if (!validTopic(entry.topic) || !isRequest(_policies[entry.topic].kind) ||
                    (!permitAvailable &&
                     _policies[entry.topic].executionOperation != EventSchedulerTypes::NoExecutionOperation))
                {
                    return {};
                }
                candidate.consumers = _dispatcher.subscriberBit(_dispatcher.requestConsumer(entry.topic)) & consumers;
                break;
            case QueueEventType::ExecutionIntent:
                if (!permitAvailable)
                {
                    return {};
                }
                candidate.consumers = entry.pendingSubscribers & consumers;
                break;
        }
        candidate.payload = entry.payload;
        candidate.topic = entry.topic;
        candidate.priority = entry.priority();
        candidate.bypassCount = entry.bypassCount;
        candidate.type = entry.type();
    }
    else if (identifier >= ResponseRecord::DeliveryOrderOffset && identifier < DeliveryOrder::Capacity)
    {
        const auto& response = _responses[identifier - ResponseRecord::DeliveryOrderOffset];
        if (response.state != EventSchedulerTypes::ResponseState::Ready || response.generation == 0)
        {
            return {};
        }
        candidate.consumers = _dispatcher.subscriberBit(response.requester) & consumers;
        candidate.payload = response.payload;
        candidate.priority = response.priority;
        candidate.bypassCount = response.bypassCount;
    }
    if (candidate.consumers != 0)
    {
        candidate.identifier = identifier;
    }
    return candidate;
}

EventScheduler::Candidate EventScheduler::selectCandidateLocked(uint16_t consumers, bool permitAvailable) const
{
    SchedulerEventQueue::Selection selection;
    Candidate best;
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        const auto id = _deliveryOrder.at(position);
        const auto candidate = candidateLocked(id, consumers, permitAvailable);
        if (!candidate.consumers)
        {
            continue;
        }
        if (selection.consider(id, candidate.priority, candidate.bypassCount))
        {
            return candidate;
        }
        if (selection.identifier == id)
        {
            best = candidate;
        }
    }
    return best;
}

bool EventScheduler::beginHandoverLocked(TaskHandle_t task, const Candidate& winner, uint16_t consumers,
                                        bool permitAvailable, CandidateHandover& handover)
{
    if (!task || handover.identifier != DeliveryOrder::InvalidIdentifier)
    {
        return false;
    }

    const auto recipients = winner.consumers & consumerMaskLocked(task);
    if (!recipients)
    {
        return false;
    }
    ConsumerId consumer = 0;
    while ((recipients & _dispatcher.subscriberBit(consumer)) == 0)
    {
        ++consumer;
    }

    if (winner.queueId)
    {
        const uint16_t subscriber = winner.type == QueueEventType::Request ? 0 : _dispatcher.subscriberBit(consumer);
        if (_queue.claimHandover(winner.queueId, subscriber, handover.queueClaim) != SchedulerEventQueue::Result::Ok)
        {
            return false;
        }
    }
    else
    {
        auto& response = _responses[winner.identifier - ResponseRecord::DeliveryOrderOffset];
        handover.responseGeneration = response.generation;
        response.state = EventSchedulerTypes::ResponseState::Delivering;
    }

    handover.watermark = _generation;
    handover.eligibleQueue = 0;
    handover.eligibleResponses = 0;
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        const auto id = _deliveryOrder.at(position);
        const auto candidate = candidateLocked(id, consumers, permitAvailable);
        if (!candidate.consumers || candidate.priority >= winner.priority)
        {
            continue;
        }
        if (candidate.queueId)
        {
            handover.eligibleQueue |= uint64_t{1} << id;
        }
        else
        {
            handover.eligibleResponses |= uint8_t{1} << (id - ResponseRecord::DeliveryOrderOffset);
        }
    }
    handover.payload = winner.payload;
    handover.identifier = winner.identifier;
    handover.consumer = consumer;
    return true;
}

bool EventScheduler::finishHandoverLocked(
    CandidateHandover& handover, bool successful, SchedulerEventQueue::Delivery& delivery)
{
    const auto identifier = handover.identifier;
    if (identifier < SchedulerEventQueue::Capacity)
    {
        if (_queue.settleHandover(handover.queueClaim, successful, delivery) != SchedulerEventQueue::Result::Ok)
        {
            return false;
        }
    }
    else if (identifier >= ResponseRecord::DeliveryOrderOffset && identifier < DeliveryOrder::Capacity)
    {
        auto& response = _responses[identifier - ResponseRecord::DeliveryOrderOffset];
        if (response.state != EventSchedulerTypes::ResponseState::Delivering ||
            response.generation != handover.responseGeneration)
        {
            return false;
        }
        if (successful)
        {
            if (!_deliveryOrder.remove(identifier))
            {
                return false;
            }
            delivery.payload = response.payload;
            delivery.removed = true;
            response = ResponseRecord{};
        }
        else
        {
            response.state = EventSchedulerTypes::ResponseState::Ready;
            delivery = SchedulerEventQueue::Delivery{};
        }
    }
    else
    {
        return false;
    }

    handover.identifier = DeliveryOrder::InvalidIdentifier;
    handover.consumer = EventSchedulerTypes::InvalidConsumer;
    handover.payload = {};
    handover.responseGeneration = 0;
    return true;
}

void EventScheduler::countBypassesLocked(const CandidateHandover& handover)
{
    const auto consumers = consumerMaskLocked();
    const bool permitAvailable = _execution.available();
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        const auto id = _deliveryOrder.at(position);
        if (id < SchedulerEventQueue::Capacity)
        {
            if ((handover.eligibleQueue & (uint64_t{1} << id)) == 0)
            {
                continue;
            }
            const auto candidate = candidateLocked(id, consumers, permitAvailable);
            if (candidate.consumers)
            {
                _queue.countBypass(candidate.queueId, handover.watermark);
            }
        }
        else if (id < DeliveryOrder::Capacity)
        {
            const auto index = id - ResponseRecord::DeliveryOrderOffset;
            if ((handover.eligibleResponses & (uint8_t{1} << index)) == 0)
            {
                continue;
            }
            if (candidateLocked(id, consumers, permitAvailable).consumers)
            {
                auto& response = _responses[index];
                SchedulerEventQueue::countBypass(response.bypassCount, response.generation, handover.watermark);
            }
        }
    }
}

bool EventScheduler::hasGenerationCapacityLocked(uint8_t additional) const
{
    uint64_t required = additional;
    for (const auto& response : _responses)
    {
        if (response.state == EventSchedulerTypes::ResponseState::Reserved)
        {
            ++required;
        }
    }
    return required <= std::numeric_limits<uint64_t>::max() - _generation;
}

bool EventScheduler::captureRequestLocked(SchedulerEventQueue::EntryId id, RequestDelivery& request) const
{
    QueueEntry entry;
    if (!_queue.inspect(id.slot(), entry) || entry.type() != QueueEventType::Request ||
        entry.responseIndex >= ResponseRecord::Capacity || !entry.payload || !validTopic(entry.topic))
    {
        return false;
    }
    const auto& response = _responses[entry.responseIndex];
    if (response.state != EventSchedulerTypes::ResponseState::Reserved || !response.payload ||
        response.generation == 0 || response.correlationId == EventSchedulerTypes::InvalidCorrelation)
    {
        return false;
    }
    request.responseGeneration = response.generation;
    request.correlationId = response.correlationId;
    request.responsePayload = response.payload;
    request.admittedMs = entry.admittedMs;
    request.responseIndex = entry.responseIndex;
    request.operation = _policies[entry.topic].executionOperation;
    return true;
}

ResponseRecord* EventScheduler::requestResponseLocked(const RequestDelivery& request)
{
    if (request.responseIndex >= ResponseRecord::Capacity)
    {
        return nullptr;
    }
    auto& response = _responses[request.responseIndex];
    return response.state == EventSchedulerTypes::ResponseState::Reserved &&
           response.generation == request.responseGeneration && response.correlationId == request.correlationId &&
           response.payload == request.responsePayload ? &response : nullptr;
}

bool EventScheduler::releaseDeliveryPayload(PayloadHandle payload)
{
    if (!payload)
    {
        return true;
    }
    const auto released = _payloadManager.release(payload, SchedulerPayloadOwner);
    if (released != PayloadManager::Result::Ok)
    {
        reportPayloadFailure("payload release", released);
        failInvariant("scheduler-owned payload could not be released");
    }
    return true;
}

bool EventScheduler::discardResponseReservation(PayloadHandle payload)
{
    if (!payload)
    {
        return true;
    }
    const auto rolledBack = _payloadManager.rollback(payload, SchedulerPayloadOwner);
    if (rolledBack == PayloadManager::Result::Ok)
    {
        return true;
    }
    reportPayloadFailure("response rollback", rolledBack);
    if (rolledBack == PayloadManager::Result::InvalidState)
    {
        // If the payload was already published, the owner must release it.
        releaseDeliveryPayload(payload);
        return false; // Cleanup succeeded through the published-payload path.
    }
    failInvariant("response reservation could not be reclaimed");
}

bool EventScheduler::prepareTerminalResponse(RequestContext& context, TerminalResponse& terminal)
{
    using Completion = EventSchedulerTypes::CompletionStatus;
    using Storage = RequestContext::Storage;
    using Result = PayloadManager::Result;
    terminal.status = context._completed ? context._status : Completion::InternalError;

    switch (context._storage)
    {
        case Storage::None:
            return true;
        case Storage::Reserved:
            if (!discardResponseReservation(context._responsePayload) ||
                context._constructionResult != Result::Count)
            {
                terminal.status = Completion::InternalError;
            }
            return true;
        case Storage::Constructed:
            if (context._completed)
            {
                const auto published = _payloadManager.publish(context._responsePayload, SchedulerPayloadOwner);
                if (published == Result::Ok)
                {
                    terminal.payload = context._responsePayload;
                    return true;
                }
                reportPayloadFailure("response payload publication", published);
            }
            terminal.status = Completion::InternalError;
            discardResponseReservation(context._responsePayload);
            return true;
        case Storage::Unavailable:
            terminal.status = Completion::InternalError;
            if (context._constructionResult != Result::ConstructionFailed)
            {
                reportPayloadFailure("response reservation unavailable", context._constructionResult);
                failInvariant("response reservation disappeared before cleanup");
            }
            return true;
        case Storage::Constructing:
            failInvariant("response construction still active after request callback");
        case Storage::Uncertain:
            reportPayloadFailure("response construction state", context._constructionResult);
            terminal.status = Completion::InternalError;
            discardResponseReservation(context._responsePayload);
            return true;
    }
    failInvariant("unknown response storage state");
}

TaskHandle_t EventScheduler::publishTerminalResponseLocked(
    const RequestDelivery& request, const TerminalResponse& terminal)
{
    auto* response = requestResponseLocked(request);
    if (!response || _generation == std::numeric_limits<uint64_t>::max() || !hasGenerationCapacityLocked(0))
    {
        return nullptr;
    }
    const auto* requester = _dispatcher.consumer(response->requester);
    if (!requester || !_deliveryOrder.append(ResponseRecord::DeliveryOrderOffset + request.responseIndex))
    {
        return nullptr;
    }
    response->payload = terminal.payload;
    response->status = terminal.status;
    response->generation = ++_generation;
    response->bypassCount = 0;
    response->state = EventSchedulerTypes::ResponseState::Ready;
    return requester->task;
}

bool EventScheduler::completeRequest(
    SchedulerEventListener& listener, TopicId topic, const RequestDelivery& request, PayloadHandle payload,
    PayloadManager::UntypedReadLease&& lease, ExecutionScheduler::PermitToken permit, bool invoke)
{
    if (!invoke || !payload)
    {
        failInvariant("confirmed request lacks its payload or required execution permit");
    }
    TerminalResponse terminal;
    {
        RequestContext context(topic, request.correlationId, std::move(lease),
                               _payloadManager, request.responsePayload, SchedulerPayloadOwner);
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
        try
        {
            listener.onRequest(context);
        }
        catch (...)
        {
            context._completed = false;
            std::fprintf(stderr, "[EventScheduler] request callback threw\n");
        }
#else
        listener.onRequest(context);
#endif
        if (!prepareTerminalResponse(context, terminal))
        {
            failInvariant("response payload cleanup incomplete");
        }
        releaseDeliveryPayload(payload);
    } // The callback lease is released before the execution permit.

    const auto nowMs = permit ? admissionMilliseconds() : 0;
    const auto task = xTaskGetCurrentTaskHandle();
    TaskHandle_t requester = nullptr;
    WakeTargets wake;
    bool permitReleased;
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        if (request.responseIndex == ResponseRecord::LifecycleIndex)
        {
            if (_lifecycleRecovering)
            {
                terminal.status = EventSchedulerTypes::CompletionStatus::Cancelled;
                if (terminal.payload)
                {
                    // Keep the permit held until all aborted callback payloads
                    // have been reclaimed. The recovery flag stays set.
                    lock.unlock();
                    releaseDeliveryPayload(terminal.payload);
                    terminal.payload = {};
                    lock.lock();
                }
            }
            else if (terminal.status != EventSchedulerTypes::CompletionStatus::Success)
            {
                _lifecycleRecovering = true;
            }
        }
        permitReleased = !permit || _execution.release(permit, nowMs);
        if (permitReleased)
        {
            requester = publishTerminalResponseLocked(request, terminal);
            if (requester)
            {
                collectWakeTargetsLocked(wake, task);
            }
        }
    }
    if (!requester)
    {
        failInvariant(permitReleased ? "terminal response could not be published" :
                                      "execution permit could not be released");
    }
    wake.notify();
    return true;
}

EventScheduler::ExecutionResult EventScheduler::requestExecution(
    ConsumerId consumer, uint8_t operation, QueuePriority priority)
{
    using Queue = SchedulerEventQueue;
    const auto task = xTaskGetCurrentTaskHandle();
    Queue::Admission admission;
    admission.admittedMs = admissionMilliseconds();
    admission.topic = operation;
    admission.type = QueueEventType::ExecutionIntent;
    admission.priority = priority;

    Queue::EntryId id;
    Queue::Result committed;
    bool rolledBack = true;
    Eviction eviction;
    WakeTargets wake;
    OrdinaryAdmissionGuard staged(*this, false);
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        if (!_dispatcher.registrationFrozen())
        {
            return {AdmissionResult::NotReady, {}};
        }
        if (_lifecycleState != LifecycleState::Running)
        {
            return {AdmissionResult::LifecycleBlocked, {}};
        }
        const auto* caller = _dispatcher.consumer(consumer);
        if (!task || !caller || caller->task != task)
        {
            return {AdmissionResult::InvalidConsumer, {}};
        }
        if (operation == EventSchedulerTypes::NoExecutionOperation || !validPriority(priority))
        {
            return {AdmissionResult::InvalidPolicy, {}};
        }
        if (_stagedOrdinary == UINT16_MAX)
        {
            return {AdmissionResult::NotReady, {}};
        }
        admission.pendingSubscribers = _dispatcher.subscriberBit(consumer);
        committed = reserveWithEvictionLocked(priority, id, eviction);
        if (eviction.removed)
        {
            // The intent may be removed before its displaced payload is reclaimed.
            ++_stagedOrdinary;
            staged.ordinary = true;
        }
        if (committed == Queue::Result::Ok)
        {
            committed = _queue.commit(id, admission);
            if (committed != Queue::Result::Ok)
            {
                rolledBack = _queue.rollback(id) == Queue::Result::Ok;
                eviction.invariantFailure = eviction.removed;
            }
            else
            {
                collectWakeTargetsLocked(wake);
            }
        }
    }
    if (!rolledBack || eviction.invariantFailure)
    {
        failInvariant("execution intent admission could not roll back its queue reservation");
    }
    if (committed != Queue::Result::Ok)
    {
        return {queueAdmissionResult(committed), {}};
    }
    wake.notify();
    releaseDeliveryPayload(eviction.payload);
    return {AdmissionResult::Accepted, ExecutionIntentToken(*this, id)};
}

bool EventScheduler::pendingExecutionLocked(ExecutionIntentToken token, TaskHandle_t task, QueueEntry& entry) const
{
    return task && token._scheduler == this && _dispatcher.registrationFrozen() &&
           _queue.current(token._id) && _queue.inspect(token._id.slot(), entry) &&
           entry.type() == QueueEventType::ExecutionIntent && SchedulerEventQueue::dispatchable(entry) &&
           !entry.has(QueueEntryFlag::DeliveryStarted) &&
           (entry.pendingSubscribers & consumerMaskLocked(task)) != 0;
}

EventScheduler::ExecutionLease EventScheduler::tryAcquireExecution(ExecutionIntentToken token)
{
    const auto task = xTaskGetCurrentTaskHandle();
    const auto nowMs = admissionMilliseconds();
    ExecutionScheduler::PermitToken permit;
    WakeTargets wake;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        QueueEntry entry;
        if (!pendingExecutionLocked(token, task, entry))
        {
            return {};
        }
        if (!_execution.available())
        {
            incrementSaturating(_deferredExecutions);
            return {};
        }
        const auto consumers = consumerMaskLocked();
        const auto winner = selectCandidateLocked(consumers, true);
        if (!winner.queueId || winner.type != QueueEventType::ExecutionIntent ||
            winner.queueId.slot() != token._id.slot())
        {
            incrementSaturating(_deferredExecutions);
            return {};
        }

        CandidateHandover handover;
        if (beginHandoverLocked(task, winner, consumers, true, handover))
        {
            const auto recipient = handover.consumer;
            SchedulerEventQueue::Delivery delivery;
            if (finishHandoverLocked(handover, true, delivery))
            {
                permit = _execution.grant(recipient, entry.topic, entry.admittedMs, nowMs);
                if (permit)
                {
                    countBypassesLocked(handover);
                    collectWakeTargetsLocked(wake);
                }
            }
        }
    }
    if (!permit)
    {
        failInvariant("eligible execution intent could not be handed over and granted");
    }
    wake.notify();
    return ExecutionLease(*this, permit);
}

bool EventScheduler::cancelExecution(ExecutionIntentToken token)
{
    const auto task = xTaskGetCurrentTaskHandle();
    SchedulerEventQueue::Result result;
    WakeTargets wake;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        QueueEntry entry;
        if (!pendingExecutionLocked(token, task, entry))
        {
            return false;
        }
        result = _queue.cancelExecutionIntent(token._id, entry);
        if (result == SchedulerEventQueue::Result::Ok)
        {
            incrementSaturating(_cancelledExecutions);
            collectWakeTargetsLocked(wake);
        }
    }
    if (result != SchedulerEventQueue::Result::Ok)
    {
        failInvariant("pending execution intent could not be removed");
    }
    wake.notify();
    progressLifecycle();
    return true;
}

void EventScheduler::releaseExecution(ExecutionScheduler::PermitToken permit) noexcept
{
    const auto nowMs = admissionMilliseconds();
    bool released;
    WakeTargets wake;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        released = _execution.release(permit, nowMs);
        if (released)
        {
            collectWakeTargetsLocked(wake);
        }
    }
    if (!released)
    {
        failInvariant("execution lease could not release its permit");
    }
    wake.notify();
    progressLifecycle();
}

EventScheduler::ExecutionLease::~ExecutionLease() noexcept
{
    reset();
}

EventScheduler::ExecutionLease::ExecutionLease(ExecutionLease&& other) noexcept
{
    swap(other);
}

EventScheduler::ExecutionLease& EventScheduler::ExecutionLease::operator=(ExecutionLease&& other) noexcept
{
    if (this != &other)
    {
        reset();
        swap(other);
    }
    return *this;
}

void EventScheduler::ExecutionLease::reset() noexcept
{
    if (_scheduler)
    {
        auto* scheduler = _scheduler;
        const auto permit = _permit;
        _scheduler = nullptr;
        _permit = {};
        scheduler->releaseExecution(permit);
    }
}

void EventScheduler::ExecutionLease::swap(ExecutionLease& other) noexcept
{
    std::swap(_permit, other._permit);
    std::swap(_scheduler, other._scheduler);
}

void EventScheduler::WakeTargets::notify() const
{
    for (uint8_t i = 0; i < count; ++i)
    {
        xTaskNotifyGive(tasks[i]);
    }
}

void EventScheduler::collectWakeTargetsLocked(WakeTargets& wake, TaskHandle_t drainingTask, uint8_t failedIdentifier)
{
    const auto winner = selectCandidateLocked(consumerMaskLocked(), _execution.available());
    if (!winner.consumers || winner.identifier == failedIdentifier)
    {
        return;
    }
    const bool requiresAcquire = winner.queueId && winner.type == QueueEventType::ExecutionIntent;
    uint16_t remaining = winner.consumers;
    for (ConsumerId index = 0; remaining && index < SchedulerEventDispatcher::MaxConsumers; ++index)
    {
        const uint16_t bit = _dispatcher.subscriberBit(index);
        if ((remaining & bit) == 0)
        {
            continue;
        }
        const auto task = _dispatcher.consumer(index)->task;
        remaining &= ~consumerMaskLocked(task);
        if (task == drainingTask && !requiresAcquire)
        {
            continue;
        }
        wake.tasks[wake.count++] = task;
    }
}

void EventScheduler::reconsiderWakeTargets(TaskHandle_t drainingTask)
{
    WakeTargets wake;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        collectWakeTargetsLocked(wake, drainingTask);
    }
    wake.notify();
}

SchedulerEventQueue::EntryId EventScheduler::evictionCandidateLocked(QueuePriority incoming) const
{
    SchedulerEventQueue::EntryId victim;
    QueuePriority victimPriority = incoming;
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        QueueEntry entry;
        const auto id = _queue.inspect(_deliveryOrder.at(position), entry);
        if (id && SchedulerEventQueue::replaceable(entry) && entry.bypassCount < SchedulerEventQueue::BypassLimit &&
            entry.priority() < victimPriority)
        {
            victim = id;
            victimPriority = entry.priority();
        }
    }
    return victim;
}

SchedulerEventQueue::Result EventScheduler::reserveWithEvictionLocked(
    QueuePriority priority, SchedulerEventQueue::EntryId& reservation, Eviction& eviction)
{
    using Queue = SchedulerEventQueue;
    if (!hasGenerationCapacityLocked(1))
    {
        return Queue::Result::GenerationExhausted;
    }
    const auto reserved = _queue.reserve(Queue::AdmissionClass::Ordinary, reservation);
    if (reserved != Queue::Result::Full)
    {
        return reserved;
    }
    const auto victim = evictionCandidateLocked(priority);
    if (!victim)
    {
        return reserved;
    }

    const auto removed = _queue.evict(victim, priority, eviction.payload);
    if (removed != Queue::Result::Ok)
    {
        eviction.invariantFailure = true;
        return removed;
    }
    eviction.removed = true;
    const auto retry = _queue.reserve(Queue::AdmissionClass::Ordinary, reservation);
    eviction.invariantFailure = retry != Queue::Result::Ok;
    return retry;
}

EventScheduler::Diagnostics EventScheduler::diagnostics() const
{
    Diagnostics result;
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        result.queue = _queue.diagnostics();
        result.execution = _execution.diagnostics();
        result.deferredExecutions = _deferredExecutions;
        result.cancelledExecutions = _cancelledExecutions;
        result.lifecycleCorrelation = _lifecycleCorrelation;
        result.lifecycleMode = _lifecycleMode;
        result.lifecycleState = _lifecycleState;
        result.stagedOrdinaryAdmissions = _stagedOrdinary;
        result.activeOrdinaryDeliveries = _activeOrdinary;
        result.cancellationCleanups = _cancellationCleanup;
        result.activeLifecycleDeliveries = _activeLifecycle;
        result.lifecycleRecovering = _lifecycleRecovering;
        for (const auto& response : _responses)
        {
            switch (response.state)
            {
                case EventSchedulerTypes::ResponseState::Free: ++result.freeResponses; break;
                case EventSchedulerTypes::ResponseState::Reserved: ++result.reservedResponses; break;
                case EventSchedulerTypes::ResponseState::Ready: ++result.readyResponses; break;
                case EventSchedulerTypes::ResponseState::Delivering: ++result.deliveringResponses; break;
            }
        }
        for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
        {
            QueueEntry entry;
            if (_queue.inspect(_deliveryOrder.at(position), entry) && entry.type() == QueueEventType::ExecutionIntent)
            {
                ++result.pendingExecutionIntents;
            }
        }
    }
    // Payload counters are sampled separately to avoid nesting metadata locks.
    result.payload = _payloadManager.diagnostics();
    return result;
}

EventScheduler::LifecycleState EventScheduler::lifecycleState() const
{
    const std::lock_guard<MetadataMutex> lock(_metadataMutex);
    return _lifecycleState;
}

bool EventScheduler::abortLifecycle(CorrelationId correlationId)
{
    {
        const std::lock_guard<MetadataMutex> lock(_metadataMutex);
        if (correlationId == EventSchedulerTypes::InvalidCorrelation || correlationId != _lifecycleCorrelation)
        {
            return false;
        }
        _lifecycleRecovering = true;
    }
    progressLifecycle();
    return true;
}

bool EventScheduler::lifecycleCandidate(uint8_t identifier) const
{
    return identifier == SchedulerEventQueue::OrdinaryCapacity ||
           identifier == ResponseRecord::DeliveryOrderOffset + ResponseRecord::LifecycleIndex;
}

bool EventScheduler::ordinaryBarrierClearLocked() const
{
    if (_stagedOrdinary != 0 || _activeOrdinary != 0 || _cancellationCleanup != 0 ||
        _execution.diagnostics().activeOperation != EventSchedulerTypes::NoExecutionOperation)
    {
        return false;
    }
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        if (_deliveryOrder.at(position) < SchedulerEventQueue::OrdinaryCapacity)
        {
            return false;
        }
    }
    for (uint8_t index = 0; index < ResponseRecord::OrdinaryCapacity; ++index)
    {
        if (_responses[index].state != EventSchedulerTypes::ResponseState::Free)
        {
            return false;
        }
    }
    return true;
}

bool EventScheduler::advanceLifecycleLocked()
{
    if (_lifecycleRecovering)
    {
        if (_activeLifecycle == 0 && _stagedOrdinary == 0 && _cancellationCleanup == 0 &&
            _responses[ResponseRecord::LifecycleIndex].state == EventSchedulerTypes::ResponseState::Free)
        {
            _lifecycleRecovering = false;
            _lifecycleCorrelation = EventSchedulerTypes::InvalidCorrelation;
            _lifecycleMode = LifecycleMode::None;
            _lifecycleState = LifecycleState::Running;
            return true;
        }
    }
    else if ((_lifecycleState == LifecycleState::Draining || _lifecycleState == LifecycleState::Cancelling) &&
             ordinaryBarrierClearLocked())
    {
        _lifecycleState = LifecycleState::Quiescent;
        return true;
    }
    return false;
}

bool EventScheduler::takeCancellationLocked(Cancellation& cancellation, bool& invariantFailure)
{
    if (!_lifecycleRecovering && _lifecycleState != LifecycleState::Cancelling)
    {
        return false;
    }
    for (uint8_t position = 0; position < _deliveryOrder.count(); ++position)
    {
        const auto identifier = _deliveryOrder.at(position);
        if (identifier >= SchedulerEventQueue::Capacity ||
            lifecycleCandidate(identifier) != _lifecycleRecovering)
        {
            continue;
        }
        QueueEntry entry;
        const auto id = _queue.inspect(identifier, entry);
        if (!id || !SchedulerEventQueue::dispatchable(entry))
        {
            continue;
        }
        cancellation.hasResponse = entry.type() == QueueEventType::Request;
        cancellation.payload = entry.payload;
        if ((cancellation.hasResponse && !captureRequestLocked(id, cancellation.request)) ||
            _cancellationCleanup == UINT16_MAX)
        {
            invariantFailure = true;
            return false;
        }

        if (entry.type() == QueueEventType::ExecutionIntent)
        {
            QueueEntry removed;
            if (_queue.cancelExecutionIntent(id, removed) != SchedulerEventQueue::Result::Ok)
            {
                invariantFailure = true;
                return false;
            }
            incrementSaturating(_cancelledExecutions);
        }
        else if (cancellation.hasResponse && !lifecycleCandidate(identifier))
        {
            QueueEntry removed;
            if (_queue.cancelRequest(id, removed) != SchedulerEventQueue::Result::Ok)
            {
                invariantFailure = true;
                return false;
            }
        }
        else if (!_queue.remove(identifier))
        {
            invariantFailure = true;
            return false;
        }
        ++_cancellationCleanup;
        return true;
    }
    return false;
}

void EventScheduler::progressLifecycle()
{
    for (;;)
    {
        WakeTargets wake;
        Cancellation cancellation;
        bool invariantFailure = false;
        bool taken;
        {
            const std::lock_guard<MetadataMutex> lock(_metadataMutex);
            taken = takeCancellationLocked(cancellation, invariantFailure);
            if (!taken && !invariantFailure && advanceLifecycleLocked())
            {
                collectWakeTargetsLocked(wake);
            }
        }
        if (invariantFailure)
        {
            failInvariant("lifecycle cancellation lost queue or response state");
        }
        if (!taken)
        {
            wake.notify();
            return;
        }

        releaseDeliveryPayload(cancellation.payload);
        if (cancellation.hasResponse)
        {
            discardResponseReservation(cancellation.request.responsePayload);
        }
        {
            std::unique_lock<MetadataMutex> lock(_metadataMutex);
            if (cancellation.hasResponse)
            {
                TerminalResponse terminal;
                terminal.status = EventSchedulerTypes::CompletionStatus::Cancelled;
                if (!publishTerminalResponseLocked(cancellation.request, terminal))
                {
                    lock.unlock();
                    failInvariant("cancelled request terminal response could not be published");
                }
            }
            --_cancellationCleanup;
            collectWakeTargetsLocked(wake);
        }
        wake.notify();
    }
}

EventScheduler::OrdinaryAdmissionGuard::~OrdinaryAdmissionGuard()
{
    if (ordinary)
    {
        scheduler.finishOrdinaryAdmission();
    }
}

void EventScheduler::finishOrdinaryAdmission()
{
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        if (_stagedOrdinary == 0)
        {
            lock.unlock();
            failInvariant("ordinary admission counter underflow");
        }
        --_stagedOrdinary;
    }
    progressLifecycle();
}

EventScheduler::DeliveryActivity::~DeliveryActivity()
{
    if (active)
    {
        scheduler.finishDeliveryActivity(lifecycle);
    }
}

void EventScheduler::finishDeliveryActivity(bool lifecycle)
{
    {
        std::unique_lock<MetadataMutex> lock(_metadataMutex);
        if (lifecycle ? _activeLifecycle == 0 : _activeOrdinary == 0)
        {
            lock.unlock();
            failInvariant("delivery activity counter underflow");
        }
        if (lifecycle)
        {
            --_activeLifecycle;
        }
        else
        {
            --_activeOrdinary;
        }
    }
    progressLifecycle();
}
