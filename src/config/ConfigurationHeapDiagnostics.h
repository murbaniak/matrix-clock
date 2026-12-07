#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#if defined(WOKWI_SIMULATION) && defined(MATRIX_CLOCK_WOKWI_HTTP_DEV)
#include <freertos/task.h>
#endif

inline void logConfigurationAllocationFailure(const char* stage, size_t requested)
{
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    Serial.printf("[CONFIG] Allocation failed (%s): requested=%u free=%u min=%u largest=%u\r\n",
                  stage, static_cast<unsigned>(requested),
                  static_cast<unsigned>(heap_caps_get_free_size(caps)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(caps)));
}

#if defined(WOKWI_SIMULATION) && defined(MATRIX_CLOCK_WOKWI_HTTP_DEV)
// One sample per call site, plus samples near the allocation floor.
inline void logConfigurationHeapSample(const char* stage, size_t bytes, bool& reported)
{
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const auto largest = heap_caps_get_largest_free_block(caps);
    if (reported && largest >= 4096)
        return;
    reported = true;
    Serial.printf("[CONFIG] Heap (%s): bytes=%u free=%u min=%u largest=%u stack=%u B\r\n",
                  stage, static_cast<unsigned>(bytes),
                  static_cast<unsigned>(heap_caps_get_free_size(caps)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)),
                  static_cast<unsigned>(largest),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

#endif

class ConfigurationHeapAllocator final : public ArduinoJson::Allocator
{
public:
    explicit ConfigurationHeapAllocator(const char* stage) : _stage(stage) {}

    void* allocate(size_t size) override
    {
        return report(std::malloc(size), size);
    }

    void deallocate(void* ptr) override
    {
        std::free(ptr);
    }

    void* reallocate(void* ptr, size_t size) override
    {
        return report(std::realloc(ptr, size), size);
    }

private:
    void* report(void* ptr, size_t size)
    {
        // A failed shrink can be harmless. Report only once per JSON document.
        if (!ptr && size != 0 && !_reported)
        {
            _reported = true;
            logConfigurationAllocationFailure(_stage, size);
        }
        return ptr;
    }

    const char* _stage;
    bool _reported = false;
};
