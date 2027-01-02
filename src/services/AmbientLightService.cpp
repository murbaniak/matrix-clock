#include "AmbientLightService.h"

#include <Arduino.h>
#include <esp_timer.h>
#include "BoardConfig.h"
#include "AmbientLightMonitor.h"
#include "../app/AppTopics.h"
#include "../events/EventScheduler.h"

#ifndef WOKWI_SIMULATION
#include <Wire.h>
#include <BH1750.h>
#endif

namespace
{
#ifndef WOKWI_SIMULATION
    // The sensor task owns the shared I2C bus. Future I2C clients should use
    // this initialization point and coordinate transactions with that owner.
    bool initializeSensorBus()
    {
        static bool initialized = false;
        if (!initialized)
        {
            initialized = Wire.begin(BoardConfig::I2C_SDA, BoardConfig::I2C_SCL,
                                     BoardConfig::I2C_FREQUENCY_HZ);
            if (initialized)
                Wire.setTimeOut(BoardConfig::I2C_TIMEOUT_MS);
        }
        return initialized;
    }

    class AmbientLightProvider
    {
    public:
        bool begin()
        {
            if (!initializeSensorBus())
                return false;
            Wire.beginTransmission(BoardConfig::BH1750_ADDRESS);
            return Wire.endTransmission() == 0 &&
                   _sensor.begin(BH1750::CONTINUOUS_HIGH_RES_MODE_2, BoardConfig::BH1750_ADDRESS, &Wire);
        }

        bool ready() { return _sensor.measurementReady(true); }
        float read() { return _sensor.readLightLevel(); }

    private:
        BH1750 _sensor;
    };
#else
    constexpr float simulatedLux(uint16_t raw)
    {
        return raw * (1000.0f / 4095.0f);
    }

    static_assert(simulatedLux(0) == 0.0f);
    static_assert(simulatedLux(4095) == 1000.0f);
    static_assert(simulatedLux(1024) > 250.0f && simulatedLux(1024) < 251.0f);
    static_assert(simulatedLux(2048) > 500.0f && simulatedLux(2048) < 501.0f);
    static_assert(simulatedLux(3072) > 750.0f && simulatedLux(3072) < 751.0f);

    class AmbientLightProvider
    {
    public:
        bool begin()
        {
            pinMode(BoardConfig::AMBIENT_SIM_FAULT, INPUT);
            return online();
        }

        bool ready() const { return true; }
        float read() const
        {
            if (!online())
                return -1;
            return simulatedLux(analogRead(BoardConfig::AMBIENT_SIM_LEVEL));
        }

    private:
        bool online() const { return digitalRead(BoardConfig::AMBIENT_SIM_FAULT) == LOW; }
    };
#endif
}

bool AmbientLightService::begin(const AmbientLightConfig& config)
{
    configure(config);
    return _task || xTaskCreatePinnedToCore(taskEntry, "AmbientLight", TaskStackBytes,
                                           this, 1, &_task, 0) == pdPASS;
}

void AmbientLightService::configure(const AmbientLightConfig& config)
{
    portENTER_CRITICAL(&_lock);
    _resetRequested |= _requested.enabled != config.enabled;
    _requested = config;
    portEXIT_CRITICAL(&_lock);
}

void AmbientLightService::taskEntry(void* context)
{
    static_cast<AmbientLightService*>(context)->run();
}

void AmbientLightService::run()
{
    using Change = AmbientLightMonitor::Change;
    enum class Pending { None, Sample, Reset };
#ifdef WOKWI_SIMULATION
    Serial.println("[LIGHT] Wokwi illumination and fault controls");
#else
    Serial.printf("[LIGHT] BH1750 high-resolution mode 2, address 0x%02X, I2C %lu Hz, timeout %u ms\r\n",
                  static_cast<unsigned>(BoardConfig::BH1750_ADDRESS),
                  static_cast<unsigned long>(BoardConfig::I2C_FREQUENCY_HZ),
                  static_cast<unsigned>(BoardConfig::I2C_TIMEOUT_MS));
#endif
    AmbientLightProvider provider;
    AmbientLightMonitor monitor;
    AmbientLightConfig applied;
    bool configured = false, reportedInitFailure = false, firstAttempt = true;
    Pending pending = Pending::None;
    const auto publish = [&] {
        return _events.publish<AmbientLightData>(AppTopics::AmbientLightChanged, monitor.measurement()) ==
               EventScheduler::AdmissionResult::Accepted;
    };
#if defined(WOKWI_SIMULATION)
    uint32_t goodReads = 0, failedReads = 0, retries = 0;
    uint64_t lastReport = 0;
#endif
    for (;;)
    {
        AmbientLightConfig requested;
        portENTER_CRITICAL(&_lock);
        requested = _requested;
        const bool reset = _resetRequested;
        _resetRequested = false;
        portEXIT_CRITICAL(&_lock);

        const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
        if (!configured || reset || !(applied == requested))
        {
            const auto change = monitor.configure(requested, now, reset);
            applied = requested;
            configured = true;
            if (change != Change::None)
            {
                pending = Pending::Reset;
                firstAttempt = true;
                reportedInitFailure = false;
            }
            Serial.printf("[LIGHT] %s, sample %lu ms, retry %lu ms, stale %lu ms, threshold %u\r\n",
                          applied.enabled ? "enabled" : "disabled",
                          static_cast<unsigned long>(applied.sampleIntervalMs),
                          static_cast<unsigned long>(applied.retryIntervalMs),
                          static_cast<unsigned long>(applied.staleTimeoutMs),
                          static_cast<unsigned>(applied.failureThreshold));
        }

        if (pending == Pending::Reset)
        {
            if (!publish())
            {
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            pending = Pending::None;
        }

        const bool wasAvailable = monitor.measurement().available;
#if defined(WOKWI_SIMULATION)
        const auto previousFailures = monitor.consecutiveFailures();
#endif
        const auto change = monitor.update(now, provider);
        if (change == Change::Initialized || change == Change::InitFailed)
        {
#if defined(WOKWI_SIMULATION)
            if (!firstAttempt)
                ++retries;
#endif
            if (change == Change::Initialized)
                Serial.println("[LIGHT] Sensor initialized, awaiting a fresh sample");
            else if (!reportedInitFailure)
            {
                Serial.println("[LIGHT] Sensor unavailable, initialization failed");
                reportedInitFailure = true;
            }
        }
        else if (change != Change::None)
        {
            pending = Pending::Sample;
            if (change == Change::Unavailable)
            {
                if (wasAvailable || !reportedInitFailure)
                {
                    Serial.println("[LIGHT] Sensor unavailable, read failure threshold reached");
                    reportedInitFailure = true;
                }
            }
            else if (change == Change::Sample && !wasAvailable)
            {
                Serial.printf("[LIGHT] %s valid measurement: %.2f lux\r\n",
                              firstAttempt ? "First" : "Recovered",
                              static_cast<double>(monitor.measurement().lux));
                reportedInitFailure = false;
            }
            else if (change == Change::Stale)
                Serial.println("[LIGHT] Measurement stale");
        }

#if defined(WOKWI_SIMULATION)
        if (change == Change::Sample)
            ++goodReads;
        else if (monitor.consecutiveFailures() > previousFailures)
            ++failedReads;
        if (now - lastReport >= 5000)
        {
            lastReport = now;
            const auto& sample = monitor.measurement();
            Serial.printf("[LIGHT] available=%u valid=%u good=%lu failed=%lu retries=%lu",
                          static_cast<unsigned>(sample.available), static_cast<unsigned>(sample.valid),
                          static_cast<unsigned long>(goodReads), static_cast<unsigned long>(failedReads),
                          static_cast<unsigned long>(retries));
            if (sample.valid)
                Serial.printf(" lux=%.2f age=%llu ms", static_cast<double>(sample.lux),
                              static_cast<unsigned long long>(now - sample.monotonicMs));
            Serial.println();
        }
#endif
        if (change == Change::InitFailed || change == Change::Unavailable)
            firstAttempt = false;
        if (pending == Pending::Sample && publish())
            pending = Pending::None;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
