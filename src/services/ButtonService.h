#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class EventQueue;

class ButtonService
{
public:
    explicit ButtonService(EventQueue& queue) : _queue(queue) {}
    bool begin();

private:
    static void taskEntry(void* context);
    void run();

    EventQueue& _queue;
    TaskHandle_t _task = nullptr;
};
