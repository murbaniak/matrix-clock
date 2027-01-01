#pragma once

#include <cstdint>

#include "EventQueue.h"

namespace EventSchedulerTypes
{
using TopicId = uint8_t;
using ConsumerId = uint8_t;
using CorrelationId = uint64_t;
using ::QueuePriority;
using ::PayloadHandle;

constexpr TopicId InvalidTopic = 0;
constexpr ConsumerId InvalidConsumer = 0xFF;
constexpr CorrelationId InvalidCorrelation = 0;
constexpr uint8_t NoExecutionOperation = 0;

enum class ResponseState : uint8_t
{
    Free,
    Reserved,
    Ready,
    Delivering
};

enum class CompletionStatus : uint8_t
{
    Success,
    Failed,
    Cancelled,
    InternalError
};

enum class AdmissionResult : uint8_t
{
    Accepted,
    NoSubscribers,
    InvalidTopic,
    InvalidConsumer,
    InvalidPolicy,
    NotReady,
    QueueFull,
    ResponseCapacityExhausted,
    PayloadCapacityExhausted,
    PayloadConstructionFailed,
    LifecycleBlocked,
    GenerationExhausted
};

struct NotificationPolicy
{
    QueuePriority priority = QueuePriority::Normal;
    bool replacePending = false;
};

enum class LifecycleMode : uint8_t { None, Restart, FactoryReset };
enum class LifecycleState : uint8_t { Running, Draining, Cancelling, Quiescent };

struct RequestPolicy
{
    QueuePriority priority = QueuePriority::Normal;
    TopicId responseTopic = InvalidTopic;
    uint8_t executionOperation = NoExecutionOperation;
    LifecycleMode lifecycle = LifecycleMode::None;
};
}
