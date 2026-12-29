#pragma once

#include <stdint.h>
#include <optional>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

class OperationScheduler
{
public:
    enum class Producer : uint8_t { Weather, ConfigurationOwner, HTTP };
    enum class Operation : uint8_t
    {
        WeatherGeocoding,
        WeatherRetrieval,
        ConfigurationSave,
        LocationSave,
        ConfigurationRead,
        ConfigurationPatch,
        RestartPersistence,
        FactoryResetPersistence,
        WebAssetRead,
        RestRead
    };
    enum class Priority : uint8_t { High, Normal, Low };

    // Zero generation denotes an invalid token.
    struct IntentToken
    {
        uint64_t generation = 0;
        Producer producer = Producer::Weather;
    };
    struct PermitToken
    {
        uint64_t generation = 0;
        Producer producer = Producer::Weather;
    };

private:
    struct StatusState
    {
        PermitToken active;
        Operation activeOperation = Operation::WeatherGeocoding; // Valid when active.generation is nonzero.
        uint8_t pendingCount = 0;
        uint64_t completed = 0;
        uint64_t deferred = 0; // Accepted requests that could not be admitted immediately.
        uint64_t cancelled = 0;
        uint32_t maximumWaitMs = 0;
        uint32_t maximumHoldMs = 0;
    };

public:
    struct Status : StatusState
    {
        std::optional<uint32_t> averageWaitMs;
        std::optional<uint32_t> averageHoldMs;
    };

    OperationScheduler() = default;
    OperationScheduler(const OperationScheduler&) = delete;
    OperationScheduler& operator=(const OperationScheduler&) = delete;

    // Use the same monotonic millisecond clock across tasks. Intervals must be
    // shorter than one full uint32_t clock cycle.
    IntentToken request(Producer producer, Operation operation, Priority priority, uint32_t nowMs);
    // Only the next eligible intent can acquire. A failed attempt leaves it pending.
    PermitToken tryAcquire(IntentToken intent, uint32_t nowMs);
    bool cancel(IntentToken intent);
    // The permit may be passed by value to another task for release.
    bool release(PermitToken permit, uint32_t nowMs);
    Status status() const;
    static uint32_t nowMs();

    class Lease
    {
    public:
        Lease() = default;
        Lease(OperationScheduler& scheduler, PermitToken permit);
        ~Lease();
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        explicit operator bool() const { return _permit.generation != 0; }
        void swap(Lease& other);
        void reset();

    private:
        OperationScheduler* _scheduler = nullptr;
        PermitToken _permit;
    };

private:
    static constexpr uint8_t PendingCapacity = 2;
    static constexpr uint8_t BypassLimit = 3;

    struct PendingIntent
    {
        uint64_t generation = 0;
        uint32_t requestedMs = 0;
        Producer producer = Producer::Weather;
        Operation operation = Operation::WeatherGeocoding;
        Priority priority = Priority::Normal;
        uint8_t bypasses = 0;
    };

    // Called with _lock held and at least one pending intent.
    uint8_t nextPending() const;
    void removePending(uint8_t index);

    mutable portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    PendingIntent _pending[PendingCapacity]{};
    StatusState _status;
    uint64_t _lastGeneration = 0;
    uint64_t _totalWaitMs = 0;
    uint64_t _totalHoldMs = 0;
    uint32_t _acquiredMs = 0;
};
