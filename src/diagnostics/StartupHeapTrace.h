#pragma once

#ifdef MATRIX_STARTUP_HEAP_TRACE
#ifndef WOKWI_SIMULATION
#error "Startup heap tracing requires Wokwi simulation"
#endif

#include <Arduino.h>
#include <cstdio>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

namespace StartupHeap
{
    struct Sample
    {
        uint32_t elapsedUs;
        size_t free, minimum, largest;
        size_t internalFree, internalMinimum, internalLargest;
    };

    inline int64_t setupStartedUs = 0;

    inline Sample read()
    {
        constexpr auto RestCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        Sample sample{};
        sample.elapsedUs = static_cast<uint32_t>(esp_timer_get_time() - setupStartedUs);
        sample.free = heap_caps_get_free_size(RestCaps);
        sample.minimum = heap_caps_get_minimum_free_size(RestCaps);
        sample.largest = heap_caps_get_largest_free_block(RestCaps);
        sample.internalFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        sample.internalMinimum = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        sample.internalLargest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        return sample;
    }

    inline void print(const char* stage, const Sample& sample)
    {
        char line[192];
        std::snprintf(line, sizeof(line),
                      "[HEAP-START] us=%lu %s rest=%u/%u/%u internal=%u/%u/%u",
                      static_cast<unsigned long>(sample.elapsedUs), stage,
                      unsigned(sample.free), unsigned(sample.minimum), unsigned(sample.largest),
                      unsigned(sample.internalFree), unsigned(sample.internalMinimum),
                      unsigned(sample.internalLargest));
        Serial.println(line);
    }

    inline void point(const char* stage) { print(stage, read()); }
}

#define STARTUP_HEAP_POINT(stage) StartupHeap::point(stage)
// Each call site runs on its existing owning task.
#define STARTUP_HEAP_ONCE(stage) do { static bool logged = false; if (!logged) { \
    logged = true; StartupHeap::point(stage); } } while (false)
#else
#define STARTUP_HEAP_POINT(stage) do {} while (false)
#define STARTUP_HEAP_ONCE(stage) do {} while (false)
#endif
