#pragma once

#include <atomic>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class EventQueue;
class ConfigurationManager;

class ButtonService
{
public:
    ButtonService(EventQueue& queue, const ConfigurationManager& configurationManager)
        : _queue(queue), _configurationManager(configurationManager) {}
    bool begin();

    // Capture before draining the event queue; false leaves cutoffMs unchanged.
    bool publicationWatermark(uint32_t& cutoffMs) const;

private:
    static void taskEntry(void* context);
    void run();

    EventQueue& _queue;
    const ConfigurationManager& _configurationManager;
    TaskHandle_t _task = nullptr;
    std::atomic<uint32_t> _publicationWatermark{0};
    std::atomic<uint32_t> _publicationWatermarkValid{0};
};
