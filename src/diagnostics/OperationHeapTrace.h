#pragma once

#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <cstdint>
#include <cstdio>
#endif

// Callers must serialize monitoring windows and hold the scheduler permit
// until this object is destroyed. ESP-IDF aggregates system-wide per-region
// minima, which may occur at different times and include other tasks' allocations.
class OperationHeapTrace final
{
public:
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    // The operation name must have static storage duration.
    explicit OperationHeapTrace(const char* operation)
        : _operation(operation),
          _freeBefore(heap_caps_get_free_size(HeapCaps)),
          _largestBefore(heap_caps_get_largest_free_block(HeapCaps)),
          _startedUs(esp_timer_get_time()),
          _startStatus(heap_caps_monitor_local_minimum_free_size_start())
    {
    }

    ~OperationHeapTrace()
    {
        const auto durationUs = esp_timer_get_time() - _startedUs;
        const bool started = _startStatus == ESP_OK;
        // -1 marks an unavailable minimum and peak when another window owns the monitor.
        const int64_t minimumDuring = started
            ? static_cast<int64_t>(heap_caps_get_minimum_free_size(HeapCaps)) : -1;
        const auto stopStatus = started ? heap_caps_monitor_local_minimum_free_size_stop() : ESP_OK;
        const auto freeAfter = heap_caps_get_free_size(HeapCaps);
        const auto largestAfter = heap_caps_get_largest_free_block(HeapCaps);
        const int64_t peakConsumption = started ? static_cast<int64_t>(_freeBefore) - minimumDuring : -1;
        const int64_t retainedBytes = static_cast<int64_t>(_freeBefore) - static_cast<int64_t>(freeAfter);

        // Keep formatting on the stack and bound the two caller-supplied labels.
        char record[384];
        const int length = std::snprintf(record, sizeof(record),
            "[OP-HEAP] operation=%.48s result=%.32s durationUs=%lld freeBefore=%zu "
            "minimumDuring=%lld freeAfter=%zu largestBefore=%zu largestAfter=%zu "
            "peakConsumption=%lld retainedBytes=%lld start=%s(%d) stop=%s(%d)\r\n",
            _operation, _result, static_cast<long long>(durationUs), _freeBefore,
            static_cast<long long>(minimumDuring), freeAfter, _largestBefore, largestAfter,
            static_cast<long long>(peakConsumption), static_cast<long long>(retainedBytes),
            started ? "ok" : "failed", static_cast<int>(_startStatus),
            !started ? "skipped" : stopStatus == ESP_OK ? "ok" : "failed", static_cast<int>(stopStatus));
        if (length > 0 && static_cast<size_t>(length) < sizeof(record))
            Serial.write(reinterpret_cast<const uint8_t*>(record), static_cast<size_t>(length));
    }

    // The result string must remain valid through destruction.
    void setResult(const char* result) { _result = result ? result : "unspecified"; }
#else
    explicit OperationHeapTrace(const char*) {}
    void setResult(const char*) {}
#endif

    OperationHeapTrace(const OperationHeapTrace&) = delete;
    OperationHeapTrace& operator=(const OperationHeapTrace&) = delete;
    OperationHeapTrace(OperationHeapTrace&&) = delete;
    OperationHeapTrace& operator=(OperationHeapTrace&&) = delete;

#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
private:
    static constexpr uint32_t HeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

    const char* _operation;
    const char* _result = "unspecified";
    size_t _freeBefore;
    size_t _largestBefore;
    int64_t _startedUs;
    esp_err_t _startStatus;
#endif
};
