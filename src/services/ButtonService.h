#pragma once

#include <atomic>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class EventScheduler;
class ConfigurationManager;

class ButtonService
{
public:
    ButtonService(EventScheduler& scheduler, const ConfigurationManager& configurationManager)
        : _scheduler(scheduler), _configurationManager(configurationManager) {}
    bool begin();

    // Capture before dispatching notifications; false leaves cutoffMs unchanged.
    bool publicationWatermark(uint32_t& cutoffMs) const;

private:
    static void taskEntry(void* context);
    void run();

    EventScheduler& _scheduler;
    const ConfigurationManager& _configurationManager;
    TaskHandle_t _task = nullptr;
    std::atomic<uint32_t> _publicationWatermark{0};
    std::atomic<uint32_t> _publicationWatermarkValid{0};
};
