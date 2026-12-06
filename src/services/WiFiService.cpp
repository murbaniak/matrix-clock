#include "WiFiService.h"
#include "RestDevelopmentServer.h"

#include <esp_timer.h>

WiFiService::WiFiService(
    const WiFiConfig& config,
    const WiFiCredentials& credentials
)
    : _config(config),
      _credentials(credentials)
{
}

bool WiFiService::begin(
    const WiFiConfig& config,
    const WiFiCredentials& credentials)
{
    if (_taskHandle != nullptr)
    {
        Serial.println(
            "[WIFI] Service already started"
        );

        return false;
    }

    if (!config.enabled)
    {
        Serial.println(
            "[WIFI] Service disabled"
        );

        return true;
    }

    if (config.ssid[0] == '\0' ||
        config.connectionTimeoutMs == 0 ||
        config.reconnectDelayMs == 0 ||
        config.pollIntervalMs == 0)
    {
        Serial.println(
            "[WIFI] Invalid configuration"
        );

        return false;
    }

    _config = config;
    _credentials = credentials;

    const BaseType_t result =
        xTaskCreatePinnedToCore(
            taskEntry,
            "WiFiService",
            TaskStackBytes,
            this,
            TaskPriority,
            &_taskHandle,
            TaskCore
        );

    if (result != pdPASS)
    {
        _taskHandle = nullptr;

        Serial.println(
            "[WIFI] Task creation failed"
        );

        return false;
    }

    return true;
}

void WiFiService::taskEntry(void* parameter)
{
    auto* service =
        static_cast<WiFiService*>(parameter);

    service->run();
}

uint64_t WiFiService::monotonicMs()
{
    return static_cast<uint64_t>(
        esp_timer_get_time()
    ) / 1000ULL;
}

void WiFiService::changeState(State state)
{
    _state = state;
    _stateStartMs = monotonicMs();
}

void WiFiService::startConnection()
{
    Serial.printf(
        "[WIFI] Connecting to '%s'...\r\n",
        _config.ssid
    );

    WiFi.begin(
        _config.ssid,
        _credentials.password,
        _config.channel
    );

    changeState(State::Connecting);
}

void WiFiService::update(uint64_t nowMs)
{
    const wl_status_t status = WiFi.status();
    uint32_t address = 0;
    if (status == WL_CONNECTED)
    {
        const auto ip = WiFi.localIP();
        for (size_t i = 0; i < 4; ++i)
            address = (address << 8) | ip[i];
    }
    _localAddress.store(address, std::memory_order_relaxed);

    switch (_state)
    {
        case State::Disconnected:
        {
            startConnection();
            break;
        }

        case State::Connecting:
        {
            if (status == WL_CONNECTED)
            {
                changeState(State::Connected);

                Serial.println("[WIFI] Connected");

                Serial.printf(
                    "[WIFI] IP address: %s\r\n",
                    WiFi.localIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] Gateway: %s\r\n",
                    WiFi.gatewayIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] DNS server: %s\r\n",
                    WiFi.dnsIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] Signal strength: %d dBm\r\n",
                    WiFi.RSSI()
                );
            }
            else if (
                nowMs - _stateStartMs >=
                _config.connectionTimeoutMs)
            {
                Serial.println(
                    "[WIFI] Connection timeout"
                );

                WiFi.disconnect();

                changeState(State::WaitingToRetry);
            }

            break;
        }

         
        case State::Connected:
        {
            if (status != WL_CONNECTED)
            {
                Serial.println(
                    "[WIFI] Connection lost"
                );

                WiFi.disconnect();

                changeState(State::WaitingToRetry);
            }

            break;
        }
        

        case State::WaitingToRetry:
        {
            if (
                nowMs - _stateStartMs >=
                _config.reconnectDelayMs)
            {
                startConnection();
            }

            break;
        }
    }
}

void WiFiService::run()
{
    Serial.printf(
        "[WIFI] Service started on core %d\r\n",
        xPortGetCoreID()
    );

    // Do not persist credentials in the ESP32
    // Wi-Fi driver's configuration storage.

    WiFi.persistent(false);

    WiFi.mode(WIFI_STA);

    // Reconnection is managed by this service.

    WiFi.setAutoReconnect(false);

    changeState(State::Disconnected);

    TickType_t pollTicks =
        pdMS_TO_TICKS(_config.pollIntervalMs);

    if (pollTicks == 0)
    {
        pollTicks = 1;
    }

    TickType_t lastWakeTime =
        xTaskGetTickCount();

    for (;;)
    {
        const auto now = monotonicMs();
        update(now);
#if MATRIX_CLOCK_READ_ONLY_HTTP
        restDevelopmentServer.updateNetwork(localAddress(), now);
#endif

        vTaskDelayUntil(
            &lastWakeTime,
            pollTicks
        );
    }
}