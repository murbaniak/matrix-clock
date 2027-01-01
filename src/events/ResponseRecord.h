#pragma once

#include "DeliveryOrder.h"
#include "EventSchedulerTypes.h"

// The scheduler owns the records and their state transitions.
struct alignas(8) ResponseRecord
{
    static constexpr uint8_t Capacity = 8;
    static constexpr uint8_t OrdinaryCapacity = 7;
    static constexpr uint8_t LifecycleIndex = 7;
    static constexpr uint8_t DeliveryOrderOffset = 64;

    EventSchedulerTypes::CorrelationId correlationId = EventSchedulerTypes::InvalidCorrelation;
    uint64_t generation = 0;
    EventSchedulerTypes::PayloadHandle payload{};
    EventSchedulerTypes::ConsumerId requester = EventSchedulerTypes::InvalidConsumer;
    EventSchedulerTypes::TopicId topic = EventSchedulerTypes::InvalidTopic;
    EventSchedulerTypes::QueuePriority priority = EventSchedulerTypes::QueuePriority::Normal;
    EventSchedulerTypes::ResponseState state = EventSchedulerTypes::ResponseState::Free;
    EventSchedulerTypes::CompletionStatus status = EventSchedulerTypes::CompletionStatus::InternalError;
    uint8_t bypassCount = 0;
};

static_assert(ResponseRecord::DeliveryOrderOffset == SchedulerEventQueue::Capacity &&
              ResponseRecord::DeliveryOrderOffset + ResponseRecord::Capacity == DeliveryOrder::Capacity &&
              DeliveryOrder::InvalidIdentifier >= DeliveryOrder::Capacity,
              "Response identifiers must fill the DeliveryOrder range after queue slots");
static_assert(ResponseRecord::LifecycleIndex == ResponseRecord::OrdinaryCapacity &&
              ResponseRecord::LifecycleIndex + 1 == ResponseRecord::Capacity,
              "The last response record must be reserved for lifecycle");

#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
static_assert(sizeof(ResponseRecord) == 32, "ESP32 response records must be 32 bytes");
#endif
