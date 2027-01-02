#include "PresenceSensorService.h"

#include <Arduino.h>
#include <esp_timer.h>
#include "BoardConfig.h"
#include "Ld2410Parser.h"
#include "PresenceMonitor.h"
#include "../app/AppTopics.h"
#include "../events/EventScheduler.h"

namespace
{
    class PresenceProvider
    {
    public:
        void start(uint64_t now)
        {
#ifdef WOKWI_SIMULATION
            pinMode(BoardConfig::PRESENCE_SIM_LEVEL, INPUT);
            pinMode(BoardConfig::PRESENCE_SIM_FAULT, INPUT);
            _lastReport = now - ReportIntervalMs;
#else
            _parser.reset();
            _lastByte = now;
            Serial2.begin(BoardConfig::RADAR_BAUD, SERIAL_8N1, BoardConfig::RADAR_RX, BoardConfig::RADAR_TX);
#endif
        }

        void stop()
        {
#ifndef WOKWI_SIMULATION
            Serial2.end();
#endif
        }

        template<typename Report>
        void poll(uint64_t now, Report report)
        {
#ifdef WOKWI_SIMULATION
            if (now - _lastReport >= ReportIntervalMs)
            {
                _lastReport = now;
                if (digitalRead(BoardConfig::PRESENCE_SIM_FAULT) == LOW)
                    report(digitalRead(BoardConfig::PRESENCE_SIM_LEVEL) == HIGH ? 2 : 0);
            }
#else
            if (now - _lastByte >= 100)
                _parser.reset();
            // At 256000 baud this drains over one 10 ms polling period of data.
            for (unsigned i = 0; i < 320 && Serial2.available() > 0; ++i)
            {
                const int byte = Serial2.read();
                if (byte < 0)
                    break;
                _lastByte = now;
                uint8_t targets;
                if (_parser.feed(static_cast<uint8_t>(byte), targets))
                    report(targets);
            }
#endif
        }

    private:
#ifdef WOKWI_SIMULATION
        static constexpr uint32_t ReportIntervalMs = 100;
        uint64_t _lastReport = 0;
#else
        Ld2410Parser _parser;
        uint64_t _lastByte = 0;
#endif
    };

    const char* state(const PresenceData& sample)
    {
        if (!sample.available)
            return "unavailable";
        if (!sample.valid)
            return "invalid/stale";
        return sample.present() ? "present" : "absent";
    }
}

bool PresenceSensorService::begin(const PresenceConfig& config)
{
    configure(config);
    return _task || xTaskCreatePinnedToCore(taskEntry, "Presence", TaskStackBytes,
                                           this, 1, &_task, 0) == pdPASS;
}

void PresenceSensorService::configure(const PresenceConfig& config)
{
    portENTER_CRITICAL(&_lock);
    _resetRequested |= _requested.enabled != config.enabled;
    _requested = config;
    portEXIT_CRITICAL(&_lock);
}

void PresenceSensorService::taskEntry(void* context)
{
    static_cast<PresenceSensorService*>(context)->run();
}

void PresenceSensorService::run()
{
    PresenceProvider provider;
    PresenceMonitor monitor;
    enum class Pending { None, Sample, Reset };
    Pending pending = Pending::None;
    bool everValid = false;
    bool waitingForFirst = true;
    uint64_t lastReport = 0;
    auto publish = [&]()
    {
        if (_events.publish<PresenceData>(AppTopics::PresenceChanged, monitor.measurement()) ==
            EventScheduler::AdmissionResult::Accepted)
            pending = Pending::None;
    };

    for (;;)
    {
        PresenceConfig config;
        portENTER_CRITICAL(&_lock);
        config = _requested;
        const bool reset = _resetRequested;
        _resetRequested = false;
        portEXIT_CRITICAL(&_lock);
        const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
        const bool wasRunning = monitor.running();
        if (monitor.configure(config, now, reset))
        {
            if (wasRunning)
                provider.stop();
            pending = Pending::Reset;
            waitingForFirst = true;
            Serial.printf("[PRESENCE] %s\r\n", config.enabled ? "enabled" : "disabled");
        }
        if (pending == Pending::Reset)
        {
            publish();
            if (pending == Pending::Reset)
            {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        }
        if (monitor.readyToStart(now))
        {
            provider.start(now);
            monitor.started(now);
            if (waitingForFirst)
                Serial.println("[PRESENCE] acquisition started, waiting for reports");
        }
        if (monitor.running())
        {
            provider.poll(now, [&](uint8_t targets)
            {
                const auto previous = monitor.measurement();
                if (!monitor.observe(targets, now))
                    return;
                const auto& sample = monitor.measurement();
                if (!previous.available)
                    Serial.printf("[PRESENCE] %s measurement: %s\r\n",
                                  everValid || !waitingForFirst ? "recovered" : "first valid", state(sample));
                else if (!previous.valid || previous.present() != sample.present())
                    Serial.printf("[PRESENCE] %s\r\n", state(sample));
                everValid = true;
                waitingForFirst = false;
                pending = Pending::Sample;
                publish();
            });
            if (monitor.tick(now))
            {
                Serial.printf("[PRESENCE] %s\r\n", state(monitor.measurement()));
                pending = Pending::Sample;
            }
            if (!monitor.running())
            {
                if (waitingForFirst)
                    Serial.println("[PRESENCE] no valid reports, retry scheduled");
                waitingForFirst = false;
                provider.stop();
            }
        }
        if (pending == Pending::Sample)
            publish();

        if (config.enabled && now - lastReport >= 5000)
        {
            lastReport = now;
            const auto& sample = monitor.measurement();
            Serial.printf("[PRESENCE] %s valid=%u available=%u moving=%u stationary=%u timestamp=%llu ms\r\n",
                          state(sample), static_cast<unsigned>(sample.valid), static_cast<unsigned>(sample.available),
                          static_cast<unsigned>(sample.valid && sample.moving),
                          static_cast<unsigned>(sample.valid && sample.stationary),
                          static_cast<unsigned long long>(sample.monotonicMs));
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
