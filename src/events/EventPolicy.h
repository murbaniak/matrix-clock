#pragma once

#include <cstdint>

enum class QueuePolicy : uint8_t
{
    FIFO,
    ReplacePending
};

enum class RetentionPolicy : uint8_t
{
    None,
    RetainLatest
};

struct EventPolicy
{
    QueuePolicy queue;
    RetentionPolicy retention;
};