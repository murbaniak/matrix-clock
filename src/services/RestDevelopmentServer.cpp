#include "RestDevelopmentServer.h"
#if MATRIX_CLOCK_READ_ONLY_HTTP

#include <Arduino.h>
#include "RestBasicAuth.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "../config/ConfigurationMailbox.h"
#include "../config/ConfigurationSerializer.h"

RestDevelopmentServer restDevelopmentServer;

namespace
{
    using RestReadModel::Route;
    constexpr unsigned WaitMs = 2000;
    constexpr unsigned RetryMs = 2000;
    constexpr auto InternalHeap = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

    void logHeap(const char* phase)
    {
        Serial.printf("[REST-DEV] Heap %s: free=%u min=%u largest=%u\r\n", phase,
                      static_cast<unsigned>(heap_caps_get_free_size(InternalHeap)),
                      static_cast<unsigned>(heap_caps_get_minimum_free_size(InternalHeap)),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(InternalHeap)));
    }

    uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }

    esp_err_t send(httpd_req_t* request, const char* data, size_t size)
    {
        httpd_resp_set_type(request, "application/json");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        return httpd_resp_send(request, data, size);
    }

    esp_err_t error(httpd_req_t* request, const char* status, const char* code, const char* message,
                    uint64_t operation = 0)
    {
        httpd_resp_set_status(request, status);
        char body[224];
        const auto size = operation
            ? std::snprintf(body, sizeof(body),
                "{\"error\":{\"code\":\"%s\",\"message\":\"%s\",\"operationId\":%llu}}",
                code, message, static_cast<unsigned long long>(operation))
            : std::snprintf(body, sizeof(body), "{\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}", code, message);
        return send(request, body, static_cast<size_t>(size));
    }

    // Serialize once using the existing Print codec. Grow only as needed and cap
    // allocation at the route's budget. The body is sent as one HTTP response.
    class Body final : public Print
    {
    public:
        explicit Body(size_t limit) : _limit(limit) {}
        ~Body() { std::free(_data); }
        size_t write(uint8_t value) override { return write(&value, 1); }
        size_t write(const uint8_t* data, size_t length) override
        {
            if (!length || length > _limit - _size)
                return 0;
            if (_size + length > _capacity)
            {
                const size_t capacity = std::min(_limit, std::max(_size + length, _capacity ? _capacity * 2 : size_t{512}));
                auto* newData = static_cast<char*>(std::realloc(_data, capacity));
                if (!newData)
                    return 0;
                _data = newData;
                _capacity = capacity;
            }
            std::memcpy(_data + _size, data, length);
            _size += length;
            return length;
        }

        esp_err_t reply(httpd_req_t* request) const { return send(request, _data, _size); }

    private:
        const size_t _limit;
        char* _data = nullptr;
        size_t _size = 0, _capacity = 0;
    };
}

void RestDevelopmentServer::initialize(const ApplicationConfig& config, const CredentialStorage& credentials)
{
    _credentials = &credentials;
    std::strcpy(_deviceName, config.device.name);
    _weatherEnabled = config.services.weather.enabled;
}

void RestDevelopmentServer::updateNetwork(uint32_t address, uint64_t now)
{
    _address.store(address);
    const bool allowed = address && _permitted.load();
    if (!allowed)
        _serving.store(false);
    if (_retrying && now - _nextAttempt < RetryMs)
        return;
    _retrying = false;

    if (_server && !_serving.load())
    {
        const auto result = httpd_stop(_server);
        if (result != ESP_OK)
        {
            Serial.printf("[REST-DEV] Stop failed: %s\r\n", esp_err_to_name(result));
            _retrying = true;
            _nextAttempt = now;
            return;
        }
        _server = nullptr;
        Serial.println("[REST-DEV] Stopped");
    }
    if (_server || !allowed)
        return;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0;
    config.task_priority = tskIDLE_PRIORITY + 1;
    config.stack_size = 6144;
    config.max_open_sockets = 2;
    config.lru_purge_enable = true;
    config.keep_alive_enable = true;
    config.keep_alive_idle = 5;
    config.keep_alive_interval = 2;
    config.keep_alive_count = 2;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    config.max_uri_handlers = 5;
    logHeap("before listener start");
    if (httpd_start(&_server, &config) == ESP_OK)
    {
        esp_err_t result = httpd_register_err_handler(_server, HTTPD_404_NOT_FOUND, routeError);
        if (result == ESP_OK)
            result = httpd_register_err_handler(_server, HTTPD_405_METHOD_NOT_ALLOWED, routeError);
        for (const auto* path : RestReadModel::paths)
        {
            if (result != ESP_OK)
                break;
            httpd_uri_t uri{};
            uri.uri = path;
            uri.method = HTTP_GET;
            uri.handler = handle;
            uri.user_ctx = this;
            result = httpd_register_uri_handler(_server, &uri);
        }
        if (result == ESP_OK)
        {
            _serving.store(true);
            logHeap("after listener start");
            Serial.println("[REST-DEV] Authenticated Wokwi read-only server started on port 80");
            return;
        }
        Serial.printf("[REST-DEV] Registration failed: %s\r\n", esp_err_to_name(result));
    }
    else
    {
        _server = nullptr;
        Serial.println("[REST-DEV] Start failed");
    }
    _retrying = true;
    _nextAttempt = now;
}

void RestDevelopmentServer::publishRuntime(const RestReadModel::Runtime& runtime)
{
    portENTER_CRITICAL(&_lock);
    _runtime = runtime;
    portEXIT_CRITICAL(&_lock);
}

void RestDevelopmentServer::publishStorage(size_t total, size_t used)
{
    portENTER_CRITICAL(&_lock);
    _storageTotal = total;
    _storageUsed = used;
    portEXIT_CRITICAL(&_lock);
}

void RestDevelopmentServer::publishStack(uint32_t display, uint32_t weather)
{
    if (display)
        _displayStack.store(display);
    if (weather)
        _weatherStack.store(weather);
}

esp_err_t RestDevelopmentServer::routeError(httpd_req_t* request, httpd_err_code_t)
{
    return restDevelopmentServer.dispatch(request, false);
}

esp_err_t RestDevelopmentServer::handle(httpd_req_t* request)
{
    return static_cast<RestDevelopmentServer*>(request->user_ctx)->dispatch(request, true);
}

esp_err_t RestDevelopmentServer::dispatch(httpd_req_t* request, bool registeredGet)
{
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");

    const int64_t started = esp_timer_get_time();
    if (nowMs() < _retryAuthenticationAt)
    {
        httpd_resp_set_hdr(request, "Retry-After", "1");
        error(request, "429 Too Many Requests", "rate_limited", "Try again in one second");
        return ESP_FAIL;
    }

    char authorization[RestBasicAuth::MaxHeader + 1]{};
    const size_t length = httpd_req_get_hdr_value_len(request, "Authorization");
    int64_t verificationUs = 0;
    bool usedDefault = false;
    const bool authenticated = length <= RestBasicAuth::MaxHeader &&
        httpd_req_get_hdr_value_str(request, "Authorization", authorization, sizeof(authorization)) == ESP_OK &&
        RestBasicAuth::verify(authorization, length, [&](const uint8_t* password, size_t size)
        {
            const int64_t before = esp_timer_get_time();
            const bool valid = _credentials && _credentials->verifyAdministratorPassword(password, size, &usedDefault);
            verificationUs = esp_timer_get_time() - before;
            return valid;
        });
    mbedtls_platform_zeroize(authorization, sizeof(authorization));

    // The configuration owner withdraws permission before marking a reset.
    // An overlapping verification must still pass the live permission gate.
    if (!_permitted.load() || !_serving.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");

    esp_err_t result;
    if (!authenticated)
    {
        if (++_consecutiveFailures == 3)
        {
            _consecutiveFailures = 0;
            _retryAuthenticationAt = nowMs() + 1000;
        }
        httpd_resp_set_hdr(request, "WWW-Authenticate", "Basic realm=\"Matrix Clock\"");
        error(request, "401 Unauthorized", "unauthorized", "Valid administrator credentials required");
        result = ESP_FAIL;
    }
    else
    {
        _consecutiveFailures = 0;
        const auto route = RestReadModel::route(request->uri);
        if (route == Route::Unknown)
            result = error(request, "404 Not Found", "not_found", "Unknown API endpoint");
        else if (!registeredGet)
        {
            httpd_resp_set_hdr(request, "Allow", "GET");
            result = error(request, "405 Method Not Allowed", "method_not_allowed", "Only GET is available");
        }
        else if (request->content_len)
        {
            error(request, "400 Bad Request", "invalid_request", "GET requires an empty body");
            result = ESP_FAIL;
        }
        else
            result = respond(request, route);
    }

    Serial.printf("[REST-DEV] Auth %s verify=%lld us request=%lld us stack=%u B\r\n",
                  usedDefault ? "default" : "record or rejected",
                  static_cast<long long>(verificationUs),
                  static_cast<long long>(esp_timer_get_time() - started),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    // Error handlers must close any connection with an unread body.
    return request->content_len ? ESP_FAIL : result;
}

esp_err_t RestDevelopmentServer::respondConfig(httpd_req_t* request)
{
    auto exchange = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
    if (!exchange)
        return error(request, "503 Service Unavailable", "busy", "Configuration exchange unavailable");
    const auto id = configurationMailbox.submit(exchange);
    if (!id)
        return error(request, "503 Service Unavailable", "busy", "Configuration owner is busy");

    using Wait = ConfigurationMailbox::WaitResult;
    const auto started = nowMs();
    Wait result;
    do
    {
        const bool expire = !_serving.load() || !_permitted.load() || nowMs() - started >= WaitMs;
        result = configurationMailbox.collect(id, exchange, expire);
        if (result == Wait::Pending)
            vTaskDelay(1);
    } while (result == Wait::Pending);
    if (result == Wait::Canceled)
        return error(request, "503 Service Unavailable", "request_canceled", "Snapshot request canceled before claim");
    if (result == Wait::OutcomeUnknown)
        return error(request, "503 Service Unavailable", "outcome_unknown", "Configuration owner already claimed the request", id);
    if (result != Wait::Ready || exchange->result != ConfigurationUpdateResult::Success)
        return error(request, "503 Service Unavailable", "unavailable", "Configuration snapshot unavailable");

    const auto& snapshot = std::get<ConfigurationSnapshot>(exchange->data);
    Body body(ConfigurationLimits::MaxConfigurationFileSize);
    if (!ConfigurationSerializer::serialize(snapshot.config, body, false))
        return error(request, "500 Internal Server Error", "serialization_failed", "Configuration JSON unavailable");
    char tag[46];
    RestReadModel::etag(snapshot.revision, tag);
    const char* persistence = snapshot.persistence == ConfigurationPersistence::Saved ? "saved" :
        snapshot.persistence == ConfigurationPersistence::Pending ? "pending" : "failed";
    httpd_resp_set_hdr(request, "ETag", tag);
    httpd_resp_set_hdr(request, "X-Config-Persistence", persistence);
    httpd_resp_set_hdr(request, "X-Config-Restart-Required", snapshot.restartRequired ? "true" : "false");
    exchange.reset();
    return body.reply(request);
}

esp_err_t RestDevelopmentServer::respond(httpd_req_t* request, Route route)
{
    if (route == Route::Config)
        return respondConfig(request);

    JsonDocument document;
    auto root = document.to<JsonObject>();
    switch (route)
    {
        case Route::System:
            RestReadModel::system(root, _deviceName, "step-33.4.1-" __DATE__ " " __TIME__, nowMs(), _address.load());
            break;
        case Route::Display:
        case Route::Sensors:
        {
            RestReadModel::Runtime runtime;
            portENTER_CRITICAL(&_lock);
            runtime = _runtime;
            portEXIT_CRITICAL(&_lock);
            if (!runtime.ready)
                return error(request, "503 Service Unavailable", "unavailable", "Display snapshot unavailable");
            if (route == Route::Display)
                RestReadModel::display(root, runtime);
            else
                RestReadModel::sensors(root, runtime, nowMs(), _weatherEnabled);
            break;
        }
        case Route::Diagnostics:
        {
            portENTER_CRITICAL(&_lock);
            const auto total = _storageTotal;
            const auto used = _storageUsed;
            portEXIT_CRITICAL(&_lock);
            RestReadModel::diagnostics(root, heap_caps_get_free_size(InternalHeap),
                heap_caps_get_minimum_free_size(InternalHeap), heap_caps_get_largest_free_block(InternalHeap),
                total, used, _displayStack.load(), _weatherStack.load(), uxTaskGetStackHighWaterMark(nullptr));
            break;
        }
        default:
            return error(request, "404 Not Found", "not_found", "Unknown API endpoint");
    }
    Body body(2048);
    if (document.overflowed() || serializeJson(document, body) != measureJson(document))
        return error(request, "500 Internal Server Error", "serialization_failed", "Response JSON unavailable");
    return body.reply(request);
}
#endif
