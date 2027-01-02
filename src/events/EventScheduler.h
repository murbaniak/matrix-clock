#pragma once

#if defined(MATRIX_EVENT_SCHEDULER_HOST_TEST) && (defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32) || defined(__XTENSA__))
#error MATRIX_EVENT_SCHEDULER_HOST_TEST is only supported in host tests
#endif

#include <mutex>
#include <utility>

#include "DeliveryOrder.h"
#include "EventDispatcher.h"
#include "EventSchedulerTypes.h"
#include "ExecutionScheduler.h"
#include "ResponseRecord.h"

#if defined(ESP_PLATFORM)
#include <freertos/portmacro.h>
#endif

class EventScheduler
{
public:
    using TopicId = EventSchedulerTypes::TopicId;
    using ConsumerId = EventSchedulerTypes::ConsumerId;
    using NotificationPolicy = EventSchedulerTypes::NotificationPolicy;
    using RequestPolicy = EventSchedulerTypes::RequestPolicy;
    using AdmissionResult = EventSchedulerTypes::AdmissionResult;
    using CorrelationId = EventSchedulerTypes::CorrelationId;
    using LifecycleMode = EventSchedulerTypes::LifecycleMode;
    using LifecycleState = EventSchedulerTypes::LifecycleState;

    struct RequestResult
    {
        AdmissionResult admission;
        CorrelationId correlationId;
    };

    // A token is local to the live scheduler that issued it. A nonempty token
    // can become stale after cancellation or acquisition.
    class ExecutionIntentToken
    {
    public:
        ExecutionIntentToken() = default;
        explicit operator bool() const noexcept { return _scheduler != nullptr && static_cast<bool>(_id); }

    private:
        friend class EventScheduler;
        ExecutionIntentToken(const EventScheduler& scheduler, SchedulerEventQueue::EntryId id)
            : _id(id), _scheduler(&scheduler) {}

        SchedulerEventQueue::EntryId _id;
        const EventScheduler* _scheduler = nullptr;
    };

    struct ExecutionResult
    {
        AdmissionResult admission;
        ExecutionIntentToken token;
    };

    struct Diagnostics
    {
        SchedulerEventQueue::Diagnostics queue;
        ExecutionScheduler::Diagnostics execution;
        PayloadManager::Diagnostics payload;
        uint8_t freeResponses = 0;
        uint8_t reservedResponses = 0;
        uint8_t readyResponses = 0;
        uint8_t deliveringResponses = 0;
        uint8_t pendingExecutionIntents = 0;
        uint32_t deferredExecutions = 0;
        uint32_t cancelledExecutions = 0;
        CorrelationId lifecycleCorrelation = EventSchedulerTypes::InvalidCorrelation;
        uint16_t stagedOrdinaryAdmissions = 0;
        uint16_t activeOrdinaryDeliveries = 0;
        uint16_t cancellationCleanups = 0;
        LifecycleMode lifecycleMode = LifecycleMode::None;
        LifecycleState lifecycleState = LifecycleState::Running;
        uint8_t activeLifecycleDeliveries = 0;
        bool lifecycleRecovering = false;
    };

    // The scheduler must outlive its leases. Release the lease only after
    // associated execution work and transient resource cleanup are complete.
    class ExecutionLease
    {
    public:
        ExecutionLease() noexcept = default;
        ~ExecutionLease() noexcept;
        ExecutionLease(const ExecutionLease&) = delete;
        ExecutionLease& operator=(const ExecutionLease&) = delete;
        ExecutionLease(ExecutionLease&& other) noexcept;
        ExecutionLease& operator=(ExecutionLease&& other) noexcept;

        explicit operator bool() const noexcept { return _scheduler != nullptr; }
        void reset() noexcept;

    private:
        friend class EventScheduler;
        ExecutionLease(EventScheduler& scheduler, ExecutionScheduler::PermitToken permit) noexcept
            : _permit(permit), _scheduler(&scheduler) {}
        void swap(ExecutionLease& other) noexcept;

        ExecutionScheduler::PermitToken _permit;
        EventScheduler* _scheduler = nullptr;
    };

    // The external payload manager must outlive the scheduler.
    explicit EventScheduler(PayloadManager& payloadManager);
    EventScheduler(const EventScheduler&) = delete;
    EventScheduler& operator=(const EventScheduler&) = delete;
    EventScheduler(EventScheduler&&) = delete;
    EventScheduler& operator=(EventScheduler&&) = delete;

    ConsumerId registerConsumer(SchedulerEventListener& listener, TaskHandle_t task);
    bool subscribeNotification(ConsumerId consumer, TopicId topic);
    bool registerRequestConsumer(ConsumerId consumer, TopicId topic);
    bool registerNotificationPolicy(TopicId topic, const NotificationPolicy& policy);
    bool registerRequestPolicy(TopicId topic, const RequestPolicy& policy);
    bool freezeRegistration();
    bool registrationFrozen() const;
    // Point-in-time snapshot of whether a committed notification is pending for this consumer.
    bool hasPendingNotification(ConsumerId consumer, TopicId topic) const;
    // Consumer identifies the calling task; dispatch may serve any consumer on
    // that task. A scheduler wake is a task-level hint for both work paths.
    // After a wake, dispatch callbacks and try each pending local intent,
    // repeating while either path makes progress before blocking again.
    // Do not clear notifications after draining: a concurrent transition can
    // have posted the wake that makes the next pass necessary.
    size_t dispatchPending(ConsumerId consumer);
    ExecutionResult requestExecution(ConsumerId consumer, uint8_t operation, QueuePriority priority);
    ExecutionLease tryAcquireExecution(ExecutionIntentToken token);
    bool cancelExecution(ExecutionIntentToken token);
    Diagnostics diagnostics() const;
    LifecycleState lifecycleState() const;
    bool abortLifecycle(CorrelationId correlationId);

    template<class T, class... Args>
    AdmissionResult publish(TopicId topic, Args&&... args)
    {
        NotificationAdmission admission;
        const auto prepared = prepareNotification(topic, admission);
        if (prepared != AdmissionResult::Accepted)
        {
            return prepared;
        }
        OrdinaryAdmissionGuard staged(*this, true);

        PayloadHandle payload;
        const auto reserved = _payloadManager.reserve<T>(SchedulerPayloadOwner, PayloadCapacity::Ordinary,
                                                         false, payload);
        if (reserved != PayloadManager::Result::Ok)
        {
            rollbackNotification(admission);
            return reserved == PayloadManager::Result::DescriptorsExhausted ||
                   reserved == PayloadManager::Result::AllocationFailed
                ? AdmissionResult::PayloadCapacityExhausted : AdmissionResult::NotReady;
        }

        const auto constructed = _payloadManager.construct<T>(payload, SchedulerPayloadOwner,
                                                              std::forward<Args>(args)...);
        if (constructed != PayloadManager::Result::Ok)
        {
            // A failing constructor already reclaims its reservation.
            if (constructed != PayloadManager::Result::ConstructionFailed)
            {
                discardResponseReservation(payload);
            }
            rollbackNotification(admission);
            return AdmissionResult::PayloadConstructionFailed;
        }
        if (_payloadManager.publish(payload, SchedulerPayloadOwner) != PayloadManager::Result::Ok)
        {
            discardResponseReservation(payload);
            rollbackNotification(admission);
            return AdmissionResult::PayloadConstructionFailed;
        }

        admission.entry.payload = payload;
        const auto result = commitNotification(admission);
        if (result != AdmissionResult::Accepted)
        {
            releaseDeliveryPayload(payload);
        }
        return result;
    }

    template<class TRequest, class TResponse, class... Args>
    RequestResult request(ConsumerId requester, TopicId topic, Args&&... args)
    {
        constexpr auto invalid = EventSchedulerTypes::InvalidCorrelation;
        RequestAdmission admission;
        const auto prepared = prepareRequest(requester, topic, admission);
        if (prepared != AdmissionResult::Accepted)
        {
            return {prepared, invalid};
        }
        OrdinaryAdmissionGuard staged(*this, admission.capacity == PayloadCapacity::Ordinary);

        auto& requestPayload = admission.entry.payload;
        const auto requestReserved = _payloadManager.reserve<TRequest>(
            SchedulerPayloadOwner, admission.capacity, false, requestPayload);
        if (requestReserved != PayloadManager::Result::Ok)
        {
            rollbackRequest(admission);
            return {payloadReservationResult(requestReserved), invalid};
        }

        PayloadHandle responsePayload;
        const auto responseReserved = _payloadManager.reserve<TResponse>(
            SchedulerPayloadOwner, admission.capacity, false, responsePayload);
        if (responseReserved != PayloadManager::Result::Ok)
        {
            discardResponseReservation(requestPayload);
            rollbackRequest(admission);
            return {payloadReservationResult(responseReserved), invalid};
        }

        const auto constructed = _payloadManager.construct<TRequest>(requestPayload, SchedulerPayloadOwner,
                                                                     std::forward<Args>(args)...);
        if (constructed != PayloadManager::Result::Ok)
        {
            if (constructed != PayloadManager::Result::ConstructionFailed)
            {
                discardResponseReservation(requestPayload);
            }
            discardResponseReservation(responsePayload);
            rollbackRequest(admission);
            return {AdmissionResult::PayloadConstructionFailed, invalid};
        }
        if (_payloadManager.publish(requestPayload, SchedulerPayloadOwner) != PayloadManager::Result::Ok)
        {
            discardResponseReservation(requestPayload);
            discardResponseReservation(responsePayload);
            rollbackRequest(admission);
            return {AdmissionResult::PayloadConstructionFailed, invalid};
        }

        const auto result = commitRequest(admission, responsePayload);
        if (result != AdmissionResult::Accepted)
        {
            releaseDeliveryPayload(requestPayload);
            discardResponseReservation(responsePayload);
            return {result, invalid};
        }
        return {AdmissionResult::Accepted, admission.correlationId};
    }

private:
#if defined(MATRIX_EVENT_SCHEDULER_HOST_TEST)
    friend struct EventSchedulerHostTestAccess;
#endif

    enum class TopicKind : uint8_t
    {
        Unregistered,
        Notification,
        ReplaceableNotification,
        Request,
        RestartRequest,
        FactoryResetRequest,
        Response
    };

    struct TopicPolicy
    {
        TopicKind kind = TopicKind::Unregistered;
        QueuePriority priority = QueuePriority::Normal;
        TopicId responseTopic = EventSchedulerTypes::InvalidTopic;
        uint8_t executionOperation = EventSchedulerTypes::NoExecutionOperation;
    };

    struct NotificationAdmission
    {
        SchedulerEventQueue::Admission entry;
        SchedulerEventQueue::EntryId reservation;
        SchedulerEventQueue::EntryId replacement;
    };

    struct RequestAdmission
    {
        SchedulerEventQueue::Admission entry;
        SchedulerEventQueue::EntryId reservation;
        uint64_t responseGeneration = 0;
        CorrelationId correlationId = EventSchedulerTypes::InvalidCorrelation;
        PayloadCapacity capacity = PayloadCapacity::Ordinary;
    };

    struct Candidate
    {
        SchedulerEventQueue::EntryId queueId;
        PayloadHandle payload;
        uint16_t consumers = 0;
        uint8_t identifier = DeliveryOrder::InvalidIdentifier;
        TopicId topic = EventSchedulerTypes::InvalidTopic;
        QueuePriority priority = QueuePriority::Low;
        uint8_t bypassCount = 0;
        QueueEventType type = QueueEventType::Notification;
    };

    struct CandidateHandover
    {
        CandidateHandover() = default;
        CandidateHandover(const CandidateHandover&) = delete;
        CandidateHandover& operator=(const CandidateHandover&) = delete;

        SchedulerEventQueue::Claim queueClaim;
        uint64_t watermark = 0;
        uint64_t eligibleQueue = 0;
        uint64_t responseGeneration = 0;
        PayloadHandle payload;
        uint8_t eligibleResponses = 0;
        uint8_t identifier = DeliveryOrder::InvalidIdentifier;
        ConsumerId consumer = EventSchedulerTypes::InvalidConsumer;
    };

    struct RequestDelivery
    {
        uint64_t responseGeneration = 0;
        CorrelationId correlationId = EventSchedulerTypes::InvalidCorrelation;
        PayloadHandle responsePayload;
        uint32_t admittedMs = 0;
        uint8_t responseIndex = SchedulerEventQueue::NoResponse;
        uint8_t operation = EventSchedulerTypes::NoExecutionOperation;
    };

    struct TerminalResponse
    {
        PayloadHandle payload;
        EventSchedulerTypes::CompletionStatus status = EventSchedulerTypes::CompletionStatus::InternalError;
    };

    struct WakeTargets
    {
        TaskHandle_t tasks[SchedulerEventDispatcher::MaxConsumers]{};
        uint8_t count = 0;

        void notify() const;
    };

    struct Eviction
    {
        PayloadHandle payload;
        bool removed = false;
        bool invariantFailure = false;
    };

    struct OrdinaryAdmissionGuard
    {
        EventScheduler& scheduler;
        bool ordinary;
        OrdinaryAdmissionGuard(EventScheduler& scheduler, bool ordinary)
            : scheduler(scheduler), ordinary(ordinary) {}
        ~OrdinaryAdmissionGuard();
    };

    struct DeliveryActivity
    {
        explicit DeliveryActivity(EventScheduler& scheduler) : scheduler(scheduler) {}
        ~DeliveryActivity();

        EventScheduler& scheduler;
        bool active = false;
        bool lifecycle = false;
    };

    struct PreparedDelivery
    {
        enum class Kind : uint8_t { Notification, Request, Response };

        PayloadManager::UntypedReadLease lease;
        RequestDelivery request;
        ExecutionScheduler::PermitToken permit;
        PayloadHandle ownedPayload;
        SchedulerEventListener* listener = nullptr;
        CorrelationId responseCorrelation = EventSchedulerTypes::InvalidCorrelation;
        EventSchedulerTypes::CompletionStatus responseStatus = EventSchedulerTypes::CompletionStatus::InternalError;
        TopicId topic = EventSchedulerTypes::InvalidTopic;
        Kind kind = Kind::Notification;
    };

    struct Cancellation
    {
        PayloadHandle payload;
        RequestDelivery request;
        bool hasResponse = false;
    };

    // Reserved for scheduler-owned payloads in the external PayloadManager.
    static constexpr PayloadManager::Owner SchedulerPayloadOwner = 0xFF;

    static bool validTopic(TopicId topic);
    static bool validPriority(QueuePriority priority);
    static bool isNotification(TopicKind kind);
    static bool isRequest(TopicKind kind);
    static LifecycleMode modeFor(TopicKind kind);
    bool routingMatchesPolicies() const;
    SchedulerEventQueue::EntryId replacementFor(TopicId topic) const;
    static AdmissionResult queueAdmissionResult(SchedulerEventQueue::Result result);
    AdmissionResult prepareNotification(TopicId topic, NotificationAdmission& admission);
    AdmissionResult commitNotification(NotificationAdmission& admission);
    void rollbackNotification(const NotificationAdmission& admission);
    static AdmissionResult payloadReservationResult(PayloadManager::Result result);
    AdmissionResult prepareRequest(ConsumerId requester, TopicId topic, RequestAdmission& admission);
    AdmissionResult commitRequest(RequestAdmission& admission, PayloadHandle responsePayload);
    ResponseRecord* reservedResponse(const RequestAdmission& admission);
    bool rollbackRequestLocked(const RequestAdmission& admission);
    void rollbackRequest(const RequestAdmission& admission);

    // All candidate and handover operations require the metadata lock.
    // The caller releases it between claim and confirmation for payload work.
    uint16_t consumerMaskLocked(TaskHandle_t task = nullptr) const;
    Candidate candidateLocked(uint8_t identifier, uint16_t consumers, bool permitAvailable) const;
    Candidate selectCandidateLocked(uint16_t consumers, bool permitAvailable) const;
    bool beginHandoverLocked(TaskHandle_t task, const Candidate& winner, uint16_t consumers,
                             bool permitAvailable, CandidateHandover& handover);
    bool finishHandoverLocked(CandidateHandover& handover, bool successful, SchedulerEventQueue::Delivery& delivery);
    void countBypassesLocked(const CandidateHandover& handover);
    bool hasGenerationCapacityLocked(uint8_t additional) const;
    bool captureRequestLocked(SchedulerEventQueue::EntryId id, RequestDelivery& request) const;
    bool prepareDelivery(ConsumerId consumer, TaskHandle_t task, DeliveryActivity& activity,
                         PreparedDelivery& prepared);
    ResponseRecord* requestResponseLocked(const RequestDelivery& request);
    bool completeRequest(SchedulerEventListener& listener, TopicId topic, const RequestDelivery& request,
                         PayloadHandle payload, PayloadManager::UntypedReadLease&& lease,
                         ExecutionScheduler::PermitToken permit, bool invoke);
    bool prepareTerminalResponse(RequestContext& context, TerminalResponse& terminal);
    bool discardResponseReservation(PayloadHandle payload);
    bool releaseDeliveryPayload(PayloadHandle payload);
    TaskHandle_t publishTerminalResponseLocked(const RequestDelivery& request, const TerminalResponse& terminal);
    bool pendingExecutionLocked(ExecutionIntentToken token, TaskHandle_t task, QueueEntry& entry) const;
    void releaseExecution(ExecutionScheduler::PermitToken permit) noexcept;
    void collectWakeTargetsLocked(WakeTargets& wake, TaskHandle_t drainingTask = nullptr,
                                  uint8_t failedIdentifier = DeliveryOrder::InvalidIdentifier);
    void reconsiderWakeTargets(TaskHandle_t drainingTask = nullptr);
    SchedulerEventQueue::EntryId evictionCandidateLocked(QueuePriority incoming) const;
    SchedulerEventQueue::Result reserveWithEvictionLocked(
        QueuePriority priority, SchedulerEventQueue::EntryId& reservation, Eviction& eviction);
    bool lifecycleCandidate(uint8_t identifier) const;
    bool ordinaryBarrierClearLocked() const;
    bool advanceLifecycleLocked();
    bool takeCancellationLocked(Cancellation& cancellation, bool& invariantFailure);
    void progressLifecycle();
    void finishOrdinaryAdmission();
    void finishDeliveryActivity(bool lifecycle);

#if defined(ESP_PLATFORM)
    class MetadataMutex
    {
    public:
        void lock() noexcept { portENTER_CRITICAL(&_mux); }
        void unlock() noexcept { portEXIT_CRITICAL(&_mux); }

    private:
        portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    };
#else
    using MetadataMutex = std::mutex;
#endif

    PayloadManager& _payloadManager;
    // Never acquire PayloadManager or backend locks while holding this lock.
    mutable MetadataMutex _metadataMutex;
    uint64_t _generation = 0;
    DeliveryOrder _deliveryOrder;
    SchedulerEventQueue _queue;
    SchedulerEventDispatcher _dispatcher;
    ExecutionScheduler _execution;
    ResponseRecord _responses[ResponseRecord::Capacity]{};
    EventSchedulerTypes::CorrelationId _lastCorrelation = EventSchedulerTypes::InvalidCorrelation;
    TopicPolicy _policies[SchedulerEventDispatcher::TopicSlots]{};
    uint32_t _deferredExecutions = 0;
    uint32_t _cancelledExecutions = 0;
    CorrelationId _lifecycleCorrelation = EventSchedulerTypes::InvalidCorrelation;
    uint16_t _stagedOrdinary = 0;
    uint16_t _activeOrdinary = 0;
    uint16_t _cancellationCleanup = 0;
    LifecycleMode _lifecycleMode = LifecycleMode::None;
    LifecycleState _lifecycleState = LifecycleState::Running;
    uint8_t _activeLifecycle = 0;
    bool _lifecycleRecovering = false;
};
