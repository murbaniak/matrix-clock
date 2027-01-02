#include "IndoorTemperatureService.h"

#include <Arduino.h>
#include <esp_timer.h>
#include "BoardConfig.h"
#include "IndoorTemperatureMonitor.h"
#include "Max6675Protocol.h"
#include "../app/AppTopics.h"
#include "../events/EventScheduler.h"

namespace
{
    class TemperatureProvider
    {
    public:
        void begin()
        {
            using namespace BoardConfig;
#ifdef WOKWI_SIMULATION
            pinMode(TEMPERATURE_SIM_FAULT, INPUT);
#else
            pinMode(MAX6675_SO, INPUT_PULLUP);
            pinMode(MAX6675_SCK, OUTPUT);
            digitalWrite(MAX6675_SCK, LOW);
            digitalWrite(MAX6675_CS, HIGH);
            pinMode(MAX6675_CS, OUTPUT);
            digitalWrite(MAX6675_CS, HIGH);
#endif
        }

        float read()
        {
            using namespace BoardConfig;
#ifdef WOKWI_SIMULATION
            if (digitalRead(TEMPERATURE_SIM_FAULT) == HIGH)
                return Max6675Protocol::simulatedTemperature(0, true);
            return Max6675Protocol::simulatedTemperature(analogRead(TEMPERATURE_SIM_LEVEL), false);
#else
            uint16_t word = 0;
            digitalWrite(MAX6675_CS, LOW);
            delayMicroseconds(1);
            for (unsigned i = 0; i < 16; ++i)
            {
                digitalWrite(MAX6675_SCK, HIGH);
                delayMicroseconds(1);
                word = (word << 1) | (digitalRead(MAX6675_SO) == HIGH);
                digitalWrite(MAX6675_SCK, LOW);
                delayMicroseconds(1);
            }
            digitalWrite(MAX6675_CS, HIGH);
            return Max6675Protocol::decode(word);
#endif
        }
    };
}

bool IndoorTemperatureService::begin(const TemperatureSensorConfig& config)
{
    configure(config);
    return _task || xTaskCreatePinnedToCore(taskEntry, "IndoorTemp", TaskStackBytes,
                                           this, 1, &_task, 0) == pdPASS;
}

void IndoorTemperatureService::configure(const TemperatureSensorConfig& config)
{
    portENTER_CRITICAL(&_lock);
    _resetRequested |= _requested.enabled != config.enabled;
    _requested = config;
    portEXIT_CRITICAL(&_lock);
}

void IndoorTemperatureService::taskEntry(void* context)
{
    static_cast<IndoorTemperatureService*>(context)->run();
}

void IndoorTemperatureService::run()
{
    using Change = IndoorTemperatureMonitor::Change;
    TemperatureProvider provider;
    IndoorTemperatureMonitor monitor;
    enum class Pending { None, Sample, Reset };
    Pending pending = Pending::Reset;
    const auto publish = [&] {
        return _events.publish<IndoorTemperatureData>(AppTopics::IndoorTemperatureChanged, monitor.measurement()) ==
               EventScheduler::AdmissionResult::Accepted;
    };
    bool everValid = false;
    uint64_t lastLog = 0;
    for (;;)
    {
        TemperatureSensorConfig config;
        portENTER_CRITICAL(&_lock);
        config = _requested;
        const bool reset = _resetRequested;
        _resetRequested = false;
        portEXIT_CRITICAL(&_lock);

        if (reset)
        {
            monitor.reset();
            pending = Pending::Reset;
            if (!config.enabled)
                Serial.println("[INDOOR] Disabled");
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
        const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
        const bool wasValid = monitor.measurement().valid;
        const auto change = monitor.update(config, now, provider);
        if (change == Change::Started)
            Serial.println("[INDOOR] Conversion started");
        else if (change == Change::Disabled)
            Serial.println("[INDOOR] Disabled");
        else if (change == Change::Invalid)
            Serial.println("[INDOOR] Invalid reading (open thermocouple or bad frame)");
        else if (change == Change::Stale)
            Serial.println("[INDOOR] Reading stale");
        else if (change == Change::Unavailable)
            Serial.println("[INDOOR] Unavailable, retry scheduled");
        else if (change == Change::Sample && (!wasValid || now - lastLog >= 5000))
        {
            const char* label = wasValid ? "Sample" : everValid ? "Recovered" : "First valid";
            Serial.printf("[INDOOR] %s: %.2f C\r\n", label, static_cast<double>(monitor.measurement().celsius));
            everValid = true;
            lastLog = now;
        }

        if (change != Change::None && change != Change::Started)
            pending = Pending::Sample;
        if (pending == Pending::Sample && publish())
            pending = Pending::None;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
