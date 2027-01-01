#pragma once

#include <cstdint>
#include <cstddef>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Event.h"
#include "DeliveryOrder.h"
#include "../core/PayloadManager.h"

enum class PublishResult : uint8_t
{
    Enqueued,
    Replaced,
    QueueFull,
    NotInitialized,
    InvalidEvent
};

class EventQueue
{
public:
    static constexpr size_t Capacity = 32;

    EventQueue() = default;

    EventQueue(const EventQueue&) = delete;

    EventQueue& operator=(const EventQueue&) = delete;

    bool begin();

    PublishResult publish(const Event& event);

    bool receive(
        Event& event,
        TickType_t timeout = portMAX_DELAY
    );

    size_t size() const;

    bool empty() const;

    constexpr size_t capacity() const
    {
        return Capacity;
    }

private:
    Event _buffer[Capacity]{};

    size_t _head = 0;
    size_t _tail = 0;
    size_t _count = 0;

    StaticSemaphore_t _mutexStorage{};
    StaticSemaphore_t _availableStorage{};

    SemaphoreHandle_t _mutex = nullptr;
    SemaphoreHandle_t _available = nullptr;

    size_t nextIndex(size_t index) const;
};

// Scheduler metadata queue. The legacy EventQueue remains the application queue
// until scheduler integration. All operations below use the caller's lock.
using PayloadHandle = PayloadManager::Handle;

enum class QueueEventType : uint8_t { Notification, Request, ExecutionIntent };
enum class QueuePriority : uint8_t { Low, Normal, High };
enum class QueueEntryFlag : uint8_t
{
    Reserved = 1 << 0,
    Committed = 1 << 1,
    Lifecycle = 1 << 2,
    Replaceable = 1 << 3,
    DeliveryStarted = 1 << 4,
    HandoverPending = 1 << 5
};

struct QueueEntry
{
    PayloadHandle payload;
    uint32_t admittedMs = 0;
    uint16_t pendingSubscribers = 0;
    uint8_t topic = 0;
    uint8_t typeAndPriority = 0;
    uint8_t responseIndex = 0xFF;
    uint8_t bypassCount = 0;
    uint8_t flags = 0;

    QueueEventType type() const;
    QueuePriority priority() const;
    bool has(QueueEntryFlag flag) const;
};

#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
static_assert(sizeof(QueueEntry) == 16, "ESP32 scheduler queue entries must be 16 bytes");
#endif

class SchedulerEventQueue
{
public:
    static constexpr size_t Capacity = 64;
    static constexpr size_t OrdinaryCapacity = 63;
    static constexpr uint8_t NoResponse = 0xFF;
    using Eligibility = uint64_t; // Bit n refers to slot n.

    enum class AdmissionClass : uint8_t { Ordinary, Lifecycle };
    enum class Result : uint8_t { Ok, Full, InvalidId, InvalidState, InvalidEvent, Protected, GenerationExhausted };

    class EntryId
    {
    public:
        EntryId() = default;
        explicit operator bool() const { return _generation != 0; }
        uint8_t slot() const { return _slot; }

    private:
        friend class SchedulerEventQueue;
        EntryId(uint8_t slot, uint64_t generation) : _generation(generation), _slot(slot) {}
        uint64_t _generation = 0;
        uint8_t _slot = 0;
    };

private:
    struct Claim
    {
        EntryId id;
        uint16_t subscriber = 0;
    };

public:
    class Handover
    {
    public:
        Handover() = default;
        Handover(const Handover&) = delete;
        Handover& operator=(const Handover&) = delete;

    private:
        friend class SchedulerEventQueue;
        Eligibility _eligible = 0;
        uint64_t _watermark = 0;
        Claim _claim;
    };

    struct Admission
    {
        PayloadHandle payload;
        uint32_t admittedMs = 0;
        uint16_t pendingSubscribers = 0;
        uint8_t topic = 0;
        QueueEventType type = QueueEventType::Notification;
        QueuePriority priority = QueuePriority::Normal;
        uint8_t responseIndex = NoResponse;
        bool replaceable = false;
    };

    struct Delivery
    {
        PayloadHandle payload;
        bool removed = false;
    };

    struct Diagnostics
    {
        uint8_t occupancy = 0;
        uint8_t peakOccupancy = 0;
        uint8_t ordinaryReservations = 0;
        uint8_t lifecycleReservations = 0;
        uint32_t admissionRejections = 0;
        uint32_t replacements = 0;
        uint32_t evictions = 0;
        uint32_t cancellations = 0;
    };

    // The order and generation counter must outlive this queue. The scheduler
    // protects both with the same caller-held lock and leaves queue slot IDs
    // to this queue. Initialize the shared counter to zero before first use.
    SchedulerEventQueue(DeliveryOrder& order, uint64_t& generation);
    SchedulerEventQueue(const SchedulerEventQueue&) = delete;
    SchedulerEventQueue& operator=(const SchedulerEventQueue&) = delete;

    Result reserve(AdmissionClass admissionClass, EntryId& id);
    // A notification with no subscribers needs no queue entry; roll back any
    // reservation for it and dispose of its payload outside the scheduler lock.
    Result commit(EntryId id, const Admission& admission);
    Result rollback(EntryId id);
    EntryId inspect(size_t slot, QueueEntry& entry) const;
    EntryId select(Eligibility eligible) const;
    Result replace(EntryId id, const Admission& admission, PayloadHandle& displaced);
    Result evict(EntryId id, QueuePriority incomingPriority, PayloadHandle& displaced);
    Result cancelRequest(EntryId id, QueueEntry& removed);
    Result cancelExecutionIntent(EntryId id, QueueEntry& removed);

    // The scheduler selects an entry under its lock, begins handover, then
    // confirms or aborts using the ticket after reacquiring the lock. Pass a
    // single pending bit for notifications and execution intents, and zero for
    // request ownership. The caller grants execution permits under its lock.
    // Keep the ticket alive until it is consumed by the same queue.
    Result beginHandover(EntryId id, uint16_t subscriber, Eligibility eligible, Handover& ticket);
    // A valid confirmation or abort consumes the ticket. Pass current
    // eligibility; lower-priority entries must be eligible at both points.
    Result finishHandover(Handover& ticket, bool successful, Eligibility eligible, Delivery& delivery);
    Diagnostics diagnostics() const { return _diagnostics; }

private:
    friend class EventScheduler;

    static constexpr uint8_t BypassLimit = 3;
    static constexpr uint8_t LifecycleResponse = 7;
    struct Selection
    {
        uint8_t identifier = DeliveryOrder::InvalidIdentifier;
        QueuePriority priority = QueuePriority::Low;

        // Returns true once the oldest protected eligible candidate is found.
        bool consider(uint8_t candidate, QueuePriority candidatePriority, uint8_t bypassCount);
    };

    static bool validAdmission(const Admission& admission, bool lifecycle);
    static void writeAdmission(QueueEntry& entry, const Admission& admission);
    static bool replaceable(const QueueEntry& entry);
    static bool dispatchable(const QueueEntry& entry);
    static bool included(Eligibility eligible, uint8_t slot);
    bool current(EntryId id) const;
    EntryId renew(uint8_t slot);
    Result reject(Result result);
    Result cancel(EntryId id, QueueEventType type, QueueEntry& removed);
    bool remove(uint8_t slot);
    Result claimHandover(EntryId id, uint16_t subscriber, Claim& claim);
    Result settleHandover(Claim& claim, bool successful, Delivery& delivery);
    void countBypasses(const Handover& ticket, Eligibility eligible);
    void countBypass(EntryId id, uint64_t watermark);
    static void countBypass(uint8_t& count, uint64_t generation, uint64_t watermark);

    QueueEntry _entries[Capacity]{};
    uint64_t _generations[Capacity]{};
    DeliveryOrder& _order;
    uint64_t& _lastGeneration;
    Diagnostics _diagnostics;
};
