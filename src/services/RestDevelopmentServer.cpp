#include "../diagnostics/StartupHeapTrace.h"
#include "RestDevelopmentServer.h"
#if MATRIX_CLOCK_HTTP

#include <Arduino.h>
#include <LittleFS.h>
#include <ESPmDNS.h>
#include <esp_mac.h>
#include "WiFiService.h"
#include "ProvisioningInput.h"
#include "../app/SettingsMailbox.h"
#include "DateTimeService.h"
#include "WeatherService.h"
#include "RestBasicAuth.h"
#include "RestRuntimeCommand.h"
#include "WebAssets.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <sys/socket.h>
#include "../config/ConfigurationMailbox.h"
#include "../config/ConfigurationPatchParser.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationManager.h"
#include "../config/ConfigurationHeapDiagnostics.h"
#include "../display/LedMatrixDriver.h"
#include "../core/FlashWriteCoordinator.h"

RestDevelopmentServer restDevelopmentServer;
extern LedMatrixDriver display;

namespace
{
    using RestReadModel::Route;
    constexpr unsigned WaitMs = 2000;
    constexpr unsigned RetryMs = 2000;
    constexpr unsigned WebAssetAdmissionMs = 50;
    constexpr unsigned RestReadAdmissionMs = 25;
    constexpr unsigned BodyBudgetMs = 5000;
    constexpr auto InternalHeap = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

    struct ResponseSelection
    {
        char statusClass = '\0';
        bool schedulerBusy = false;
    };

    // Response helpers execute synchronously on the single HTTP server task.
    ResponseSelection* currentResponse = nullptr;

    void selectResponseStatus(httpd_req_t* request, const char* status, bool schedulerBusy = false)
    {
        if (currentResponse)
        {
            currentResponse->statusClass = status[0];
            currentResponse->schedulerBusy = schedulerBusy;
        }
        httpd_resp_set_status(request, status);
    }

    void increment(uint32_t& count)
    {
        if (count != UINT32_MAX)
            ++count;
    }

    void logHeap(const char* phase)
    {
        Serial.printf("[REST-DEV] Heap %s: free=%u min=%u largest=%u\r\n", phase,
                      static_cast<unsigned>(heap_caps_get_free_size(InternalHeap)),
                      static_cast<unsigned>(heap_caps_get_minimum_free_size(InternalHeap)),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(InternalHeap)));
    }

    uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }

    const char* persistenceStatus(ConfigurationPersistence status)
    {
        return status == ConfigurationPersistence::Saved ? "saved" :
            status == ConfigurationPersistence::Pending ? "pending" : "failed";
    }

    const char* weatherStatus(WeatherStatus status)
    {
        switch (status)
        {
            case WeatherStatus::Valid: return "valid";
            case WeatherStatus::Stale: return "stale";
            case WeatherStatus::Unavailable: return "unavailable";
        }
        return "unavailable";
    }

    const char* locationStatus(WeatherService::LocationStatus status)
    {
        using Status = WeatherService::LocationStatus;
        switch (status)
        {
            case Status::Pending: return "pending";
            case Status::AwaitingSave: return "awaiting-save";
            case Status::Terminal: return "terminal";
            case Status::Resolved: return "resolved";
        }
        return "unknown";
    }

    const char* operationName(OperationScheduler::Operation operation)
    {
        using Operation = OperationScheduler::Operation;
        switch (operation)
        {
            case Operation::WeatherGeocoding: return "geocode";
            case Operation::WeatherRetrieval: return "weather";
            case Operation::ConfigurationSave: return "config-save";
            case Operation::LocationSave: return "location-save";
            case Operation::ConfigurationRead: return "config-read";
            case Operation::ConfigurationPatch: return "config-patch";
            case Operation::RestartPersistence: return "restart";
            case Operation::FactoryResetPersistence: return "factory-reset";
            case Operation::WebAssetRead: return "web-asset";
            case Operation::RestRead: return "rest-read";
        }
        return "unknown";
    }

    template<typename T>
    void setOptionalMs(JsonObject object, const char* key, const std::optional<T>& value)
    {
        if (value.has_value())
            object[key] = *value;
        else
            object[key] = nullptr;
    }

    esp_err_t send(httpd_req_t* request, const char* data, size_t size)
    {
        httpd_resp_set_type(request, "application/json");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        return httpd_resp_send(request, data, size);
    }

    esp_err_t restReadBusy(httpd_req_t* request)
    {
        static constexpr char body[] =
            R"({"error":{"code":"scheduler_busy","message":"REST read operation deferred"}})";
        selectResponseStatus(request, "503 Service Unavailable", true);
        httpd_resp_set_hdr(request, "Retry-After", "1");
        return send(request, body, sizeof(body) - 1);
    }

    esp_err_t error(httpd_req_t* request, const char* status, const char* code, const char* message,
                    uint64_t operation = 0)
    {
        selectResponseStatus(request, status, std::strcmp(code, "scheduler_busy") == 0);
        char body[224];
        const auto size = operation
            ? std::snprintf(body, sizeof(body),
                "{\"error\":{\"code\":\"%s\",\"message\":\"%s\",\"operationId\":%llu}}",
                code, message, static_cast<unsigned long long>(operation))
            : std::snprintf(body, sizeof(body), "{\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}", code, message);
        return send(request, body, static_cast<size_t>(size));
    }

    constexpr char PasswordPath[] = "/api/v1/system/password";
    constexpr char NetworkPath[] = "/api/v1/system/network";
    constexpr char ScanPath[] = "/api/v1/system/network/scan";
    constexpr char ConnectPath[] = "/api/v1/system/network/connect";
    constexpr char MutationOperationsPrefix[] = "/api/v1/config/operations/";
    constexpr char PatchOperationsRoute[] = "/api/v1/config/operations/*";
    static_assert(ConfigurationPatchParser::MaxPayloadSize == AsyncMutationSlot::PayloadCapacity);

#if defined(MATRIX_HTTP_HEAP_TRACE) && MATRIX_HTTP_HEAP_TRACE
    // Dispatch and its helpers run on the single HTTP server task.
    constexpr uint8_t HttpHeapDispatchLimit = 32;
    uint8_t httpHeapDispatchCount = 0;

    const char* httpHeapRoute(Route route)
    {
        switch (route)
        {
            case Route::Config: return "config";
            case Route::System: return "system";
            case Route::Display: return "display";
            case Route::Sensors: return "sensors";
            case Route::Diagnostics: return "diagnostics";
            default: return "unknown";
        }
    }

    const char* httpHeapRoute(const httpd_req_t& request)
    {
        if (request.method != HTTP_GET)
            return "non-get";
        if (WebAssets::find(request.uri))
            return "asset";
        if (RestRequestPath::matches(request.uri, NetworkPath))
            return "network";
        if (std::strncmp(request.uri, MutationOperationsPrefix, sizeof(MutationOperationsPrefix) - 1) == 0)
            return "mutation-status";
        return httpHeapRoute(RestReadModel::route(request.uri));
    }

    const char* activeHeapOperation(const OperationScheduler* scheduler)
    {
        if (!scheduler)
            return "unavailable";
        const auto status = scheduler->status();
        if (!status.active.generation)
            return "idle";
        return operationName(status.activeOperation);
    }

    void httpHeapPoint(const char* route, const char* phase, const char* operation = "-")
    {
        if (httpHeapDispatchCount == 0 || httpHeapDispatchCount > HttpHeapDispatchLimit)
            return;

        const auto timestamp = static_cast<unsigned long long>(esp_timer_get_time());
        const auto free = static_cast<unsigned>(heap_caps_get_free_size(InternalHeap));
        const auto minimum = static_cast<unsigned>(heap_caps_get_minimum_free_size(InternalHeap));
        const auto largest = static_cast<unsigned>(heap_caps_get_largest_free_block(InternalHeap));
        // Print directly to avoid a formatting buffer or a long printf allocation.
        Serial.print("[HEAP-HTTP] us=");
        Serial.print(timestamp);
        Serial.print(" dispatch=");
        Serial.print(httpHeapDispatchCount);
        Serial.print(" route=");
        Serial.print(route);
        Serial.print(" phase=");
        Serial.print(phase);
        Serial.print(" active=");
        Serial.print(operation);
        Serial.print(" free=");
        Serial.print(free);
        Serial.print(" min=");
        Serial.print(minimum);
        Serial.print(" largest=");
        Serial.println(largest);
    }

    class HttpHeapDispatch
    {
    public:
        HttpHeapDispatch(const httpd_req_t& request, const OperationScheduler* scheduler)
            : _scheduler(scheduler)
        {
            if (httpHeapDispatchCount <= HttpHeapDispatchLimit)
                ++httpHeapDispatchCount;
            if (httpHeapDispatchCount <= HttpHeapDispatchLimit)
            {
                _route = httpHeapRoute(request);
                httpHeapPoint(_route, "entry", activeHeapOperation(_scheduler));
            }
        }

        ~HttpHeapDispatch()
        {
            if (_route)
                httpHeapPoint(_route, "exit", activeHeapOperation(_scheduler));
        }

        void authenticated() const
        {
            if (_route)
                httpHeapPoint(_route, "authenticated");
        }

    private:
        const OperationScheduler* _scheduler;
        const char* _route = nullptr;
    };
#define HTTP_HEAP_POINT(route, phase) httpHeapPoint(route, phase)
#else
#define HTTP_HEAP_POINT(route, phase) do {} while (false)
#endif

    void formatMutationId(const AsyncMutationSlot::OperationId& id, char (&text)[54])
    {
        constexpr char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < id.boot.size(); ++i)
        {
            text[2 * i] = hex[id.boot[i] >> 4];
            text[2 * i + 1] = hex[id.boot[i] & 15];
        }
        std::snprintf(text + 32, sizeof(text) - 32, "-%llu", static_cast<unsigned long long>(id.sequence));
    }

    AsyncMutationSlot::OperationId parseMutationId(const char* text)
    {
        AsyncMutationSlot::OperationId id;
        const auto hex = [](char c)
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        for (auto& byte : id.boot)
        {
            const int high = hex(*text++);
            if (high < 0)
                return {};
            const int low = hex(*text++);
            if (low < 0)
                return {};
            byte = static_cast<uint8_t>(high * 16 + low);
        }
        if (*text++ != '-' || *text < '1' || *text > '9')
            return {};
        do
        {
            const auto digit = static_cast<unsigned>(*text++ - '0');
            if (id.sequence > (UINT64_MAX - digit) / 10)
                return {};
            id.sequence = id.sequence * 10 + digit;
        } while (*text >= '0' && *text <= '9');
        return !*text || *text == '?' ? id : AsyncMutationSlot::OperationId{};
    }

    struct PatchRejection
    {
        unsigned status;
        const char* code;
        const char* message;
    };

    PatchRejection patchRejection(ConfigurationUpdateResult result)
    {
        using Update = ConfigurationUpdateResult;
        switch (result)
        {
            case Update::RevisionConflict:
                return {412, "revision_mismatch", "Configuration revision changed"};
            case Update::ValidationFailed:
                return {422, "validation_failed", "Configuration patch rejected"};
            case Update::OperationConflict:
            case Update::ResetPending:
                return {409, "operation_conflict", "Runtime command unavailable in the current state"};
            case Update::ResourceUnavailable:
                return {503, "unavailable", "Configuration patch resources unavailable"};
            default:
                return {503, "unavailable", "Owner operation unavailable"};
        }
    }

    constexpr char BusyDocument[] = R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Matrix Clock busy</title>
<p>The device is temporarily busy.</p>
<a id="retry" href="/">Retry</a>
<script>
(() => {
  const key = 'matrix-clock-root-retry';
  document.getElementById('retry').onclick = () => {
    try { sessionStorage.removeItem(key); } catch {}
  };
  try {
    const now = Date.now();
    const saved = sessionStorage.getItem(key);
    const [deadline, delay] = saved === null ? [now + 60000, 1000] : saved.split(':').map(Number);
    if (!Number.isSafeInteger(deadline) || deadline > now + 60000 ||
        ![1000, 2000, 4000].includes(delay) || now + delay >= deadline) return;
    const next = deadline + ':' + Math.min(delay * 2, 4000);
    sessionStorage.setItem(key, next);
    if (sessionStorage.getItem(key) !== next) return;
    setTimeout(() => {
      if (Date.now() < deadline) location.reload();
    }, delay);
  } catch {}
})();
</script></html>)HTML";

    esp_err_t assetSchedulerBusy(httpd_req_t* request, const WebAssets::Asset& asset, bool identity)
    {
        selectResponseStatus(request, "503 Service Unavailable", true);
        httpd_resp_set_hdr(request, "Retry-After", "1");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        if (!identity || std::strcmp(asset.route, "/") != 0)
            return httpd_resp_send(request, nullptr, 0);
        httpd_resp_set_type(request, asset.type);
        httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
        return httpd_resp_send(request, BusyDocument, sizeof(BusyDocument) - 1);
    }

    bool parseEtag(const char* tag, ConfigurationRevision& revision)
    {
        if (std::strlen(tag) < 36 || tag[0] != '"' || tag[33] != '-')
            return false;
        const auto hex = [](char c) -> int
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        for (size_t i = 0; i < revision.boot.size(); ++i)
        {
            const int high = hex(tag[1 + 2 * i]);
            const int low = hex(tag[2 + 2 * i]);
            if (high < 0 || low < 0)
                return false;
            revision.boot[i] = static_cast<uint8_t>(16 * high + low);
        }

        const char* digit = tag + 34;
        if (*digit < '0' || *digit > '9' || (*digit == '0' && digit[1] != '"'))
            return false;
        unsigned long long value = 0;
        do
        {
            value = value * 10 + (*digit++ - '0');
            if (value > UINT32_MAX)
                return false;
        } while (*digit >= '0' && *digit <= '9');
        if (digit[0] != '"' || digit[1] != '\0')
            return false;
        revision.revision = static_cast<uint32_t>(value);
        return true;
    }

    bool sameOrigin(httpd_req_t* request)
    {
        char origin[128]{}, host[120]{};
        if (!httpd_req_get_hdr_value_len(request, "Origin"))
            return httpd_req_get_hdr_value_str(request, "Origin", origin, sizeof(origin)) == ESP_ERR_NOT_FOUND;
        return httpd_req_get_hdr_value_str(request, "Origin", origin, sizeof(origin)) == ESP_OK &&
               httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) == ESP_OK &&
               host[0] && !std::strpbrk(host, "/?#@, \t") &&
               std::strncmp(origin, "http://", 7) == 0 && strcasecmp(origin + 7, host) == 0;
    }

    bool readBody(httpd_req_t* request, char* bytes, size_t size, unsigned budgetMs = BodyBudgetMs)
    {
        const int socket = httpd_req_to_sockfd(request);
        const auto deadline = nowMs() + budgetMs;
        char discard[128];
        size_t offset = 0;
        while (offset < size)
        {
            const auto now = nowMs();
            if (now >= deadline)
                return false;
            const auto remaining = std::min<uint64_t>(2000, deadline - now);
            const timeval timeout{static_cast<long>(remaining / 1000),
                                  static_cast<long>((remaining % 1000) * 1000)};
            if (setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0)
                return false;
            const size_t chunk = bytes ? size - offset : std::min(size - offset, sizeof(discard));
            const int count = httpd_req_recv(request, bytes ? bytes + offset : discard, chunk);
            if (!bytes)
                mbedtls_platform_zeroize(discard, sizeof(discard));
            if (count <= 0)
                return false;
            offset += static_cast<size_t>(count);
        }
        return nowMs() <= deadline;
    }

    esp_err_t rejectMutation(httpd_req_t* request, const char* status, const char* code, const char* message)
    {
        // Consume small, already-sent uploads before sending a rejection.
        // A waiting Expect client, slow body or large upload must not stall
        // the single HTTP task or trigger the SDK's unrestricted purge.
        constexpr size_t MaxDiscardBytes = 6144;
        constexpr unsigned DiscardBudgetMs = 500;
        if (request->content_len && request->content_len <= MaxDiscardBytes &&
            !httpd_req_get_hdr_value_len(request, "Expect"))
            readBody(request, nullptr, request->content_len, DiscardBudgetMs);
        return error(request, status, code, message);
    }

    struct RequestBody
    {
        std::unique_ptr<char[]> bytes;
        size_t size;
        bool secret;
        ~RequestBody()
        {
            if (bytes && secret)
                mbedtls_platform_zeroize(bytes.get(), size);
        }
    };

    // Serialize once using the existing Print codec. Grow only as needed and cap
    // allocation at the route's budget. The body is sent as one HTTP response.
    class Body final : public Print
    {
    public:
        explicit Body(size_t limit) : _limit(limit) {}
        ~Body() { std::free(_data); }
        bool reserve(size_t capacity)
        {
            if (!capacity || capacity > _limit)
                return false;
            auto* data = static_cast<char*>(std::realloc(_data, capacity));
            if (!data)
            {
                logConfigurationAllocationFailure("HTTP response", capacity);
                return false;
            }
            _data = data;
            _capacity = capacity;
            return true;
        }
        size_t write(uint8_t value) override { return write(&value, 1); }
        size_t write(const uint8_t* data, size_t length) override
        {
            if (!length || length > _limit - _size)
                return 0;
            if (_size + length > _capacity)
            {
                const size_t capacity = std::min(_limit, std::max(_size + length, _capacity ? _capacity * 2 : size_t{512}));
                if (!reserve(capacity))
                    return 0;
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

class RestDevelopmentServer::RequestStatisticsScope
{
public:
    explicit RequestStatisticsScope(RestDevelopmentServer& server)
        : _server(server), _startedUs(esp_timer_get_time())
    {
        currentResponse = &_response;
        portENTER_CRITICAL(&_server._lock);
        increment(_server._httpCounts.totalRequests);
        portEXIT_CRITICAL(&_server._lock);
    }

    ~RequestStatisticsScope()
    {
        const auto durationUs = static_cast<uint64_t>(esp_timer_get_time() - _startedUs);
        currentResponse = nullptr;
        portENTER_CRITICAL(&_server._lock);
        auto& counts = _server._httpCounts;
        if (asset)
            increment(counts.assetRequests);
        if (rest)
            increment(counts.restRequests);
        if (_response.statusClass == '4')
            increment(counts.clientErrorResponses);
        if (_response.statusClass == '5')
            increment(counts.serverErrorResponses);
        if (_response.schedulerBusy)
            increment(counts.schedulerBusyResponses);
        if (authenticationFailed)
            increment(counts.authenticationFailures);
        if (_server._completedRequests != UINT64_MAX)
            ++_server._completedRequests;
        _server._lastRequestDurationUs = durationUs;
        _server._maxRequestDurationUs = std::max(_server._maxRequestDurationUs, durationUs);
        _server._totalRequestDurationUs += std::min(durationUs, UINT64_MAX - _server._totalRequestDurationUs);
        portEXIT_CRITICAL(&_server._lock);
    }

    bool asset = false;
    bool rest = false;
    bool authenticationFailed = false;

private:
    RestDevelopmentServer& _server;
    int64_t _startedUs;
    ResponseSelection _response;
};

RestDevelopmentServer::HttpStatistics RestDevelopmentServer::httpStatistics() const
{
    HttpStatistics snapshot;
    portENTER_CRITICAL(&_lock);
    static_cast<RequestCounts&>(snapshot) = _httpCounts;
    const auto completed = _completedRequests;
    const auto totalUs = _totalRequestDurationUs;
    const auto lastUs = _lastRequestDurationUs;
    const auto maxUs = _maxRequestDurationUs;
    portEXIT_CRITICAL(&_lock);

    if (completed)
    {
        snapshot.lastRequestDurationMs = lastUs / 1000;
        snapshot.averageRequestDurationMs = totalUs / completed / 1000;
        snapshot.maxRequestDurationMs = maxUs / 1000;
    }
    return snapshot;
}

void RestDevelopmentServer::initialize(const ApplicationConfig& config, const CredentialStorage& credentials,
                                       const ConfigurationManager& configuration, const DateTimeService& dateTime,
                                        const WeatherService& weather,
                                       WiFiService& wifi, SettingsMailbox& settings, OperationScheduler& scheduler,
                                       const FlashWriteCoordinator& flashWriteCoordinator)
{
    _scheduler = &scheduler;
    _dateTime = &dateTime;
    _weather = &weather;
    _flashWriteCoordinator = &flashWriteCoordinator;
    _credentials = &credentials;
    _configuration = &configuration;
    _wifi = &wifi;
    _settings = &settings;
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK)
        std::snprintf(_hostname, sizeof(_hostname), "matrixclock-%02x%02x", mac[4], mac[5]);
    std::strcpy(_deviceName, config.device.name);
}

void RestDevelopmentServer::updateNetwork(uint32_t address, uint64_t now)
{
    if (_wifiReservation.load() && !_wifi->stationBusy() && _wifiReservation.exchange(false))
        _settings->releaseSystemOperation();
    _address.store(address);
    const bool allowed = address && _permitted.load() && _flashWriteCoordinator;
    if (_mdnsAddress && (!allowed || address != _mdnsAddress))
    {
        _mdnsReady = false;
        MDNS.end();
        _mdnsAddress = 0;
    }
    if (allowed && _serving.load() && !_mdnsAddress && _hostname[0])
    {
        _mdnsAddress = address;
        STARTUP_HEAP_ONCE("mdns.before");
        _mdnsReady = MDNS.begin(_hostname);
        if (_mdnsReady.load())
            MDNS.addService("http", "tcp", 80);
        STARTUP_HEAP_ONCE("mdns.after");
    }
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
    config.stack_size = 8192;
    config.max_open_sockets = 2;
    config.lru_purge_enable = true;
    config.keep_alive_enable = true;
    config.keep_alive_idle = 5;
    config.keep_alive_interval = 2;
    config.keep_alive_count = 2;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 11 + sizeof(RestRuntimeCommand::Paths) / sizeof(*RestRuntimeCommand::Paths) +
        sizeof(WebAssets::Files) / sizeof(*WebAssets::Files);
    logHeap("before listener start");
    STARTUP_HEAP_ONCE("httpd.before");
    const auto serverStarted = httpd_start(&_server, &config);
    STARTUP_HEAP_ONCE("httpd.start.returned");
    if (serverStarted == ESP_OK)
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
        for (const auto& asset : WebAssets::Files)
        {
            if (result != ESP_OK)
                break;
            httpd_uri_t uri{};
            uri.uri = asset.route;
            uri.method = HTTP_GET;
            uri.handler = handle;
            uri.user_ctx = this;
            result = httpd_register_uri_handler(_server, &uri);
        }
        if (result == ESP_OK)
        {
            httpd_uri_t uri{};
            uri.uri = "/api/v1/config";
            uri.method = HTTP_PATCH;
            uri.handler = handle;
            uri.user_ctx = this;
            result = httpd_register_uri_handler(_server, &uri);
            if (result == ESP_OK)
            {
                uri.uri = PasswordPath;
                uri.method = HTTP_POST;
                result = httpd_register_uri_handler(_server, &uri);
            }
            for (const auto* path : RestRuntimeCommand::Paths)
            {
                if (result != ESP_OK)
                    break;
                uri.uri = path;
                result = httpd_register_uri_handler(_server, &uri);
            }
            for (const auto* path : {ScanPath, ConnectPath, NetworkPath})
            {
                if (result != ESP_OK)
                    break;
                uri.uri = path;
                uri.method = path == NetworkPath ? HTTP_GET : HTTP_POST;
                result = httpd_register_uri_handler(_server, &uri);
            }
            if (result == ESP_OK)
            {
                uri.uri = PatchOperationsRoute;
                uri.method = HTTP_GET;
                result = httpd_register_uri_handler(_server, &uri);
            }
        }
        if (result == ESP_OK)
        {
            STARTUP_HEAP_ONCE("httpd.routes.ready");
            _serving.store(true);
            logHeap("after listener start");
            Serial.println("[REST] Authenticated REST server started on port 80");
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

esp_err_t RestDevelopmentServer::dispatch(httpd_req_t* request, bool registeredRoute)
{
    RequestStatisticsScope statistics(*this);
#if defined(MATRIX_HTTP_HEAP_TRACE) && MATRIX_HTTP_HEAP_TRACE
    HttpHeapDispatch heapTrace(*request, _scheduler);
#endif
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
#if defined(MATRIX_HTTP_HEAP_TRACE) && MATRIX_HTTP_HEAP_TRACE
    if (authenticated)
        heapTrace.authenticated();
#endif

    // The configuration owner withdraws permission before marking a reset.
    // An overlapping verification must still pass the live permission gate.
    if (!_permitted.load() || !_serving.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");

    esp_err_t result;
    if (!authenticated)
    {
        statistics.authenticationFailed = true;
        if (++_consecutiveFailures == 3)
        {
            _consecutiveFailures = 0;
            _retryAuthenticationAt = nowMs() + 1000;
        }
        httpd_resp_set_hdr(request, "WWW-Authenticate", "Basic realm=\"Matrix Clock\"");
        rejectMutation(request, "401 Unauthorized", "unauthorized", "Valid administrator credentials required");
        result = ESP_FAIL;
    }
    else
    {
        _consecutiveFailures = 0;
        const auto route = RestReadModel::route(request->uri);
        const bool mutationStatus = std::strncmp(request->uri, MutationOperationsPrefix,
                                              sizeof(MutationOperationsPrefix) - 1) == 0;
        const auto* asset = WebAssets::find(request->uri);
        const bool networkRead = RestRequestPath::matches(request->uri, NetworkPath);
        const bool networkWrite = RestRequestPath::matches(request->uri, ScanPath) ||
                                  RestRequestPath::matches(request->uri, ConnectPath);
        const bool postPath = RestRequestPath::matches(request->uri, PasswordPath) ||
            RestRuntimeCommand::route(request->uri) != RestRuntimeCommand::Route::None || networkWrite;
        statistics.asset = asset != nullptr;
        statistics.rest = !asset && (route != Route::Unknown || postPath || networkRead || mutationStatus);
        if (route == Route::Unknown && !postPath && !asset && !networkRead && !mutationStatus)
            result = error(request, "404 Not Found", "not_found", "Unknown API endpoint");
        else if (!registeredRoute)
        {
            httpd_resp_set_hdr(request, "Allow", postPath ? "POST" : route == Route::Config ? "GET, PATCH" : "GET");
            result = error(request, "405 Method Not Allowed", "method_not_allowed", "Method is unavailable for this endpoint");
        }
        else if (request->method != HTTP_GET && configurationMailbox.asyncMutation.blocksHttpMutations())
            result = rejectMutation(request, "503 Service Unavailable", "mutation_pending", "System operation in progress");
        else if (networkRead || networkWrite)
            result = network(request);
        else if (request->method != HTTP_GET && _wifi->stationBusy())
            result = rejectMutation(request, "409 Conflict", "busy", "Wi-Fi change in progress");
        else if (request->method != HTTP_GET)
            result = mutate(request);
        else if (request->content_len)
        {
            error(request, "400 Bad Request", "invalid_request", "GET requires an empty body");
            result = ESP_FAIL;
        }
        else if (asset)
            result = sendAsset(request, *asset);
        else if (mutationStatus)
            result = respondMutationStatus(request);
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

esp_err_t RestDevelopmentServer::sendAsset(httpd_req_t* request, const WebAssets::Asset& asset)
{
    char encodings[WebAssets::MaxAcceptEncodingBytes + 1]{};
    const auto header = httpd_req_get_hdr_value_str(request, "Accept-Encoding", encodings, sizeof(encodings));
    if (header != ESP_OK && header != ESP_ERR_NOT_FOUND)
        return error(request, "400 Bad Request", "invalid_request", "Accept-Encoding header is too long");
    const auto encoding = WebAssets::acceptEncoding(header == ESP_OK ? encodings : nullptr);
    httpd_resp_set_hdr(request, "Vary", "Accept-Encoding");
    if (!encoding.gzip)
    {
        if (encoding.identity)
            return error(request, "406 Not Acceptable", "not_acceptable", "Web assets require gzip");
        selectResponseStatus(request, "406 Not Acceptable");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        return httpd_resp_send(request, nullptr, 0);
    }

    using Scheduler = OperationScheduler;
    Scheduler::Lease permit(*_scheduler, tryAcquire(Scheduler::Operation::WebAssetRead,
                                                     Scheduler::Priority::Normal, WebAssetAdmissionMs));
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");
    if (!permit)
        return assetSchedulerBusy(request, asset, encoding.identity);

    if (!LittleFS.exists(asset.file))
        return error(request, "404 Not Found", "not_found", "Web asset unavailable");

    auto file = LittleFS.open(asset.file, FILE_READ);
    if (!file || file.isDirectory() || !file.size())
        return error(request, "500 Internal Server Error", "unavailable", "Web asset unreadable");

    struct Chunk { unsigned char bytes[WebAssets::ChunkBytes]; };
    auto buffer = std::unique_ptr<Chunk>(new (std::nothrow) Chunk);
    if (!buffer)
        return error(request, "503 Service Unavailable", "unavailable", "Web response buffer unavailable");
    HTTP_HEAP_POINT("asset", "file-and-chunk-live");

    httpd_resp_set_type(request, asset.type);
    httpd_resp_set_hdr(request, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(request, "Connection", "close");
    const bool sent = WebAssets::stream(file, file.size(), buffer->bytes,
        [request](const unsigned char* bytes, size_t size)
        {
            return httpd_resp_send_chunk(request, reinterpret_cast<const char*>(bytes), size) == ESP_OK;
        });
    if (!sent)
        return ESP_FAIL;
    return httpd_resp_send_chunk(request, nullptr, 0);
}

OperationScheduler::PermitToken RestDevelopmentServer::tryAcquire(
    OperationScheduler::Operation operation, OperationScheduler::Priority priority, unsigned budgetMs)
{
    const auto deadline = nowMs() + budgetMs;
    if (!_serving.load() || !_permitted.load())
        return {};

    const auto intent = _scheduler->request(OperationScheduler::Producer::HTTP, operation,
                                            priority, OperationScheduler::nowMs());
    if (!intent.generation)
        return {};

    while (nowMs() < deadline && _serving.load() && _permitted.load())
    {
        const auto permit = _scheduler->tryAcquire(intent, OperationScheduler::nowMs());
        if (permit.generation)
            return permit;
        vTaskDelay(1);
    }
    _scheduler->cancel(intent);
    return {};
}

esp_err_t RestDevelopmentServer::respondConfig(httpd_req_t* request)
{
    using Scheduler = OperationScheduler;
    Scheduler::Lease permit(*_scheduler, tryAcquire(Scheduler::Operation::ConfigurationRead,
                                                     Scheduler::Priority::Normal, RestReadAdmissionMs));
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Configuration snapshot unavailable");
    if (!permit)
    {
        httpd_resp_set_hdr(request, "Retry-After", "1");
        return error(request, "503 Service Unavailable", "scheduler_busy", "Configuration operation in progress");
    }

    auto exchange = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
    if (!exchange)
        return error(request, "503 Service Unavailable", "busy", "Configuration exchange unavailable");
    if (!_serving.load() || !_permitted.load() || !_configuration ||
        !_configuration->copySnapshot(exchange->data.emplace<ConfigurationSnapshot>()))
        return error(request, "503 Service Unavailable", "unavailable", "Configuration snapshot unavailable");
    HTTP_HEAP_POINT("config", "snapshot-copied");
    exchange->permit.swap(permit);
    return respondSnapshot(request, std::move(exchange));
}

esp_err_t RestDevelopmentServer::respondMutationStatus(httpd_req_t* request)
{
    const auto id = parseMutationId(request->uri + sizeof(MutationOperationsPrefix) - 1);
    const auto status = configurationMailbox.asyncMutation.status(id);
    using Outcome = AsyncMutationSlot::Outcome;
    if (status.outcome == Outcome::Unknown)
        return error(request, "404 Not Found", "not_found", "Configuration operation not found");

    char operationId[54];
    formatMutationId(id, operationId);
    char body[288];
    int size;
    if (status.kind != MutationKind::Patch)
    {
        const bool factoryReset = status.kind == MutationKind::FactoryReset;
        const char* kind = factoryReset ? "factory-reset" : "restart";
        const bool resetPending = status.outcome == Outcome::ResetPending;
        if (status.outcome == Outcome::Rejected || resetPending)
        {
            using Update = ConfigurationUpdateResult;
            const auto rejection = resetPending
                ? PatchRejection{409, "reset_pending", "Factory reset requires boot recovery"}
                : status.result == Update::PersistenceFailed
                ? PatchRejection{500, "persistence_failed", factoryReset
                    ? "Factory reset could not be prepared" : "Configuration could not be persisted"}
                : patchRejection(status.result);
            size = std::snprintf(body, sizeof(body),
                "{\"operationId\":\"%s\",\"kind\":\"%s\",\"status\":\"%s\","
                "\"error\":{\"httpStatus\":%u,\"code\":\"%s\",\"message\":\"%s\"}}",
                operationId, kind, resetPending ? "reset_pending" : "failed",
                rejection.status, rejection.code, rejection.message);
        }
        else
        {
            const char* state = status.outcome == Outcome::Queued ? "queued" :
                status.outcome == Outcome::Executing ? "executing" : "rebooting";
            size = std::snprintf(body, sizeof(body),
                "{\"operationId\":\"%s\",\"kind\":\"%s\",\"status\":\"%s\"}", operationId, kind, state);
        }
    }
    else if (status.outcome == Outcome::Applied)
    {
        char tag[46];
        RestReadModel::etag({id.boot, status.appliedRevision}, tag);
        httpd_resp_set_hdr(request, "ETag", tag);
        size = std::snprintf(body, sizeof(body),
            "{\"operationId\":\"%s\",\"status\":\"applied\",\"etag\":\"\\\"%.*s\\\"\"}",
            operationId, static_cast<int>(std::strlen(tag) - 2), tag + 1);
    }
    else if (status.outcome == Outcome::Rejected)
    {
        const auto rejection = patchRejection(status.result);
        size = std::snprintf(body, sizeof(body),
            "{\"operationId\":\"%s\",\"status\":\"rejected\",\"httpStatus\":%u,"
            "\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}",
            operationId, rejection.status, rejection.code, rejection.message);
    }
    else
    {
        size = std::snprintf(body, sizeof(body), "{\"operationId\":\"%s\",\"status\":\"%s\"}",
                             operationId, status.outcome == Outcome::Queued ? "queued" : "executing");
    }
    if (size < 0 || static_cast<size_t>(size) >= sizeof(body))
        return error(request, "500 Internal Server Error", "serialization_failed", "Operation status unavailable");
    return send(request, body, static_cast<size_t>(size));
}

esp_err_t RestDevelopmentServer::network(httpd_req_t* request)
{
    if (request->method == HTTP_GET)
    {
        if (request->content_len)
            return rejectMutation(request, "400 Bad Request", "invalid_request", "GET requires an empty body");
        using Scheduler = OperationScheduler;
        Scheduler::Lease permit(*_scheduler, tryAcquire(Scheduler::Operation::RestRead,
            Scheduler::Priority::Normal, RestReadAdmissionMs));
        if (!_serving.load() || !_permitted.load())
            return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");
        if (!permit)
            return restReadBusy(request);

        JsonDocument document;
        auto root = document.to<JsonObject>();
        _wifi->stationStatus(root);
        root["ssid"] = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String();
        root["mac"] = WiFi.macAddress();
        if (WiFi.status() == WL_CONNECTED)
            root["rssi"] = WiFi.RSSI();
        if (_hostname[0])
        {
            root["hostname"] = String(_hostname) + ".local";
            root["mdns"] = _mdnsReady.load();
        }

        const auto snapshot = _wifi->associationStatistics();
        auto association = root["associationStatistics"].to<JsonObject>();
        association["connected"] = snapshot.active;
        association["successfulConnections"] = snapshot.successfulAssociations;
        association["reconnects"] = snapshot.reconnects;
        association["disconnections"] = snapshot.disconnections;
        if (snapshot.durationMs)
            association["connectionDurationSeconds"] = *snapshot.durationMs / 1000;
        else
            association["connectionDurationSeconds"] = nullptr;
        if (snapshot.lastDisconnectionReason)
            association["lastDisconnectionReason"] = *snapshot.lastDisconnectionReason;
        else
            association["lastDisconnectionReason"] = nullptr;
        if (snapshot.channel)
            association["channel"] = *snapshot.channel;
        else
            association["channel"] = nullptr;

        String encoded;
        serializeJson(document, encoded);
        HTTP_HEAP_POINT("network", "encoded");
        return send(request, encoded.c_str(), encoded.length());
    }
    if (!sameOrigin(request))
        return rejectMutation(request, "403 Forbidden", "forbidden", "Cross-origin mutation rejected");
    if (RestRequestPath::matches(request->uri, ScanPath))
    {
        if (request->content_len)
            return rejectMutation(request, "400 Bad Request", "invalid_request", "Scan requires an empty body");
        if (!_wifi->requestStationScan())
            return error(request, "409 Conflict", "busy", "Wi-Fi is busy");
        selectResponseStatus(request, "202 Accepted");
        return send(request, "{\"status\":\"accepted\"}", 21);
    }
    char type[32]{};
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
        std::strcmp(type, "application/octet-stream") != 0)
        return rejectMutation(request, "415 Unsupported Media Type", "unsupported_media_type", "Expected octet-stream");
    struct Input
    {
        char bytes[101]{};
        WiFiCredentials candidate{};
        ~Input() { mbedtls_platform_zeroize(this, sizeof(*this)); }
    } input;
    const size_t size = request->content_len;
    if (size < 6 || size > sizeof(input.bytes))
        return rejectMutation(request, "400 Bad Request", "invalid_request", "Invalid credentials");
    if (!readBody(request, input.bytes, size))
        return error(request, "400 Bad Request", "invalid_request", "Request body incomplete");
    uint32_t id = 0;
    for (size_t i = 0; i < 4; ++i)
        id = (id << 8) | static_cast<uint8_t>(input.bytes[i]);
    const size_t nameSize = static_cast<uint8_t>(input.bytes[4]);
    if (!id || nameSize >= size - 4 ||
        !ProvisioningInput::copy(input.bytes + 5, nameSize, input.bytes + 5 + nameSize,
                                 size - 5 - nameSize, input.candidate))
        return error(request, "400 Bad Request", "invalid_request", "Invalid credentials");
    if (!_settings->reserveSystemOperation())
        return error(request, "409 Conflict", "busy", "Another operation is active");
    if (!_wifi->reserveStation(input.candidate, id))
    {
        _settings->releaseSystemOperation();
        return error(request, "409 Conflict", "busy", "Wi-Fi is busy");
    }
    _wifiReservation = true;
    selectResponseStatus(request, "202 Accepted");
    const auto sent = send(request, "{\"status\":\"accepted\"}", 21);
    _wifi->acknowledgeStation(sent == ESP_OK);
    return sent;
}

esp_err_t RestDevelopmentServer::mutate(httpd_req_t* request)
{
    const bool patch = request->method == HTTP_PATCH;
    const bool password = !patch && RestRequestPath::matches(request->uri, PasswordPath);
    const auto runtime = RestRuntimeCommand::route(request->uri);
    if (!sameOrigin(request))
        return rejectMutation(request, "403 Forbidden", "forbidden", "Cross-origin mutation rejected");
    char type[40]{};
    const auto* expectedType = patch ? "application/merge-patch+json" : "application/json";
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
        strcasecmp(type, expectedType) != 0)
        return rejectMutation(request, "415 Unsupported Media Type", "unsupported_media_type", "Unsupported Content-Type");
    if (request->content_len > (patch ? ConfigurationPatchParser::MaxPayloadSize : 256U))
        return rejectMutation(request, "413 Payload Too Large", "payload_too_large", "Request body exceeds limit");
    if (!request->content_len || !httpd_req_get_hdr_value_len(request, "Content-Length"))
        return rejectMutation(request, "400 Bad Request", "invalid_request", "Request body and Content-Length required");

    ConfigurationRevision revision;
    if (patch)
    {
        char tag[46]{};
        if (!httpd_req_get_hdr_value_len(request, "If-Match"))
            return rejectMutation(request, "428 Precondition Required", "precondition_required", "If-Match is required");
        if (httpd_req_get_hdr_value_str(request, "If-Match", tag, sizeof(tag)) != ESP_OK ||
            !parseEtag(tag, revision))
            return rejectMutation(request, "400 Bad Request", "invalid_request", "One strong configuration ETag is required");

        auto& slot = configurationMailbox.asyncMutation;
        const auto reception = slot.reserve(revision);
        if (!reception.id)
            return rejectMutation(request, "503 Service Unavailable", "mutation_pending",
                                  "A configuration mutation or system operation is pending");
        const size_t length = request->content_len;
        if (!readBody(request, reception.payload, length))
        {
            slot.cancelReception(reception.id);
            return error(request, "400 Bad Request", "invalid_request", "Request body incomplete");
        }
        if (!_serving.load() || !_permitted.load() || !slot.publish(reception.id, length))
        {
            slot.cancelReception(reception.id);
            return error(request, "503 Service Unavailable", "unavailable", "Configuration operation unavailable");
        }

        char operationId[54];
        formatMutationId(reception.id, operationId);
        char body[96];
        const auto size = std::snprintf(body, sizeof(body),
            "{\"operationId\":\"%s\",\"status\":\"queued\"}", operationId);
        selectResponseStatus(request, "202 Accepted");
        return send(request, body, static_cast<size_t>(size));
    }

    using Route = RestRuntimeCommand::Route;
    ConfigurationMailbox::Request command;
    {
        RequestBody body{std::unique_ptr<char[]>(new (std::nothrow) char[request->content_len]),
                         request->content_len, password};
        if (!body.bytes)
            return error(request, "503 Service Unavailable", "unavailable", "Request storage unavailable");
        if (!readBody(request, body.bytes.get(), body.size))
            return error(request, "400 Bad Request", "invalid_request", "Request body incomplete");

        JsonDocument document;
        const auto parsed = ConfigurationPatchParser::parse(body.bytes.get(), body.size, document);
        using ParseError = ConfigurationPatchParser::Error;
        switch (parsed.error)
        {
            case ParseError::Success:
                break;
            case ParseError::TooLarge:
                return error(request, "413 Payload Too Large", "payload_too_large", "Request body exceeds limit");
            case ParseError::MalformedJson:
                return error(request, "400 Bad Request", "invalid_request", "Malformed JSON");
            case ParseError::NoMemory:
                return error(request, "503 Service Unavailable", "unavailable", "Request storage unavailable");
            case ParseError::IncompleteObject:
                return error(request, "400 Bad Request", "invalid_request", "A complete JSON object is required");
        }
        const size_t members = parsed.members;
        const auto object = document.as<JsonObjectConst>();
        LedMatrixTestPattern testSelection = LedMatrixTestPattern::None;
        if (!password && !(runtime == Route::DisplayTest
            ? RestRuntimeCommand::parseDisplayTest(object, members, testSelection)
            : members == 1 && RestRuntimeCommand::valid(runtime, object)))
            return error(request, "422 Unprocessable Entity", "validation_failed", "Invalid runtime command");
        if (runtime == Route::Restart || runtime == Route::FactoryReset)
        {
            if (!_serving.load() || !_permitted.load())
                return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");

            auto& slot = configurationMailbox.asyncMutation;
            const bool factoryReset = runtime == Route::FactoryReset;
            const auto id = slot.stageSystem(factoryReset ? MutationKind::FactoryReset : MutationKind::Restart);
            if (!id)
                return error(request, "503 Service Unavailable", "mutation_pending",
                             "A configuration mutation or system operation is pending");

            char operationId[54];
            formatMutationId(id, operationId);
            char response[120];
            const auto size = std::snprintf(response, sizeof(response),
                "{\"operationId\":\"%s\",\"kind\":\"%s\",\"status\":\"queued\"}",
                operationId, factoryReset ? "factory-reset" : "restart");
            selectResponseStatus(request, "202 Accepted");
            const auto sent = send(request, response, static_cast<size_t>(size));
            slot.finishSystemAdmission(id, sent == ESP_OK);
            return sent;
        }

        command.reset(new (std::nothrow) ConfigurationRequest);
        if (!command)
            return error(request, "503 Service Unavailable", "busy", "Configuration exchange unavailable");
        if (password)
        {
            const auto value = document["newPassword"].as<JsonString>();
            bool valid = members == 1 && document.size() == 1 && value.size() > 0 &&
                value.size() <= CredentialStorage::MaxAdministratorPassword;
            for (size_t i = 0; i < value.size(); ++i)
                valid &= static_cast<uint8_t>(value.c_str()[i]) >= 32 && static_cast<uint8_t>(value.c_str()[i]) <= 126;
            if (valid)
            {
                auto& change = command->data.emplace<AdministratorPasswordChange>();
                change.size = value.size();
                std::memcpy(change.bytes, value.c_str(), change.size);
            }
            if (value.c_str())
                mbedtls_platform_zeroize(const_cast<char*>(value.c_str()), value.size());
            if (!valid)
                return error(request, "422 Unprocessable Entity", "validation_failed", "Invalid password request");
        }
        else if (runtime == Route::DisplayTest)
            command->data.emplace<DisplayTestCommand>().selection = testSelection;
        else
        {
            auto& navigation = command->data.emplace<DisplayNavigation>();
            if (object["enabled"].is<bool>())
            {
                navigation.setEnabled = true;
                navigation.enabled = object["enabled"].as<bool>();
            }
        }
    }
    return exchange(request, std::move(command), password);
}

esp_err_t RestDevelopmentServer::exchange(httpd_req_t* request, ConfigurationMailbox::Request exchange,
                                           bool password)
{
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");
    if (auto* change = std::get_if<AdministratorPasswordChange>(&exchange->data))
        change->submittedUs = esp_timer_get_time();
    const bool displayCommand = exchange->isDisplayCommand();
    bool suspended = false;
    const auto id = configurationMailbox.submit(exchange, &suspended);
    if (!id)
    {
        if (suspended)
            return error(request, "409 Conflict", "operation_conflict", "System command in progress");
        return error(request, "503 Service Unavailable", "busy", "Configuration owner is busy");
    }

    using Wait = ConfigurationMailbox::WaitResult;
    const auto started = nowMs();
    Wait result;
    do
    {
        const bool expire = !_serving.load() || !_permitted.load() || nowMs() - started >= (password ? 5000 : WaitMs);
        result = configurationMailbox.collect(id, exchange, expire);
        if (result == Wait::Pending)
            vTaskDelay(1);
    } while (result == Wait::Pending);
    if (result == Wait::Canceled)
        return error(request, "503 Service Unavailable", "request_canceled", "Request canceled before claim");
    if (result == Wait::OutcomeUnknown)
        return error(request, "503 Service Unavailable", "outcome_unknown", "Configuration owner already claimed the request", id);
    if (result != Wait::Ready)
        return error(request, "503 Service Unavailable", "unavailable", "Owner response unavailable");
    using Update = ConfigurationUpdateResult;
    if (exchange->result == Update::OperationConflict ||
        (exchange->result == Update::ResetPending && displayCommand))
        return error(request, "409 Conflict", "operation_conflict", "Runtime command unavailable in the current state");
    if (exchange->result == Update::RevisionConflict)
        return error(request, "412 Precondition Failed", "revision_mismatch", "Configuration revision changed");
    if (exchange->result == Update::ValidationFailed)
        return error(request, "422 Unprocessable Entity", "validation_failed", "Configuration patch rejected");
    if (exchange->result == Update::PersistenceFailed && password)
        return error(request, "500 Internal Server Error", "persistence_failed", "Password could not be saved");
    if (exchange->result != Update::Success)
        return error(request, "503 Service Unavailable", "unavailable", "Owner operation unavailable");
    if (password)
    {
        selectResponseStatus(request, "204 No Content");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        return httpd_resp_send(request, nullptr, 0);
    }
    if (displayCommand)
    {
        JsonDocument document;
        RestReadModel::display(document.to<JsonObject>(), std::get<DisplayNavigation>(exchange->data));
        Body body(512);
        if (document.overflowed() || serializeJson(document, body) != measureJson(document))
            return error(request, "500 Internal Server Error", "serialization_failed", "Display JSON unavailable");
        return body.reply(request);
    }

    return respondSnapshot(request, std::move(exchange));
}

esp_err_t RestDevelopmentServer::respondSnapshot(httpd_req_t* request, ConfigurationMailbox::Request response)
{
    OperationScheduler::Lease permit;
    auto exchange = std::move(response);
    exchange->permit.swap(permit);
    const auto& snapshot = std::get<ConfigurationSnapshot>(exchange->data);
    Body body(ConfigurationLimits::MaxConfigurationFileSize);
    {
        ConfigurationHeapAllocator allocator("HTTP configuration JSON");
        JsonDocument document(&allocator);
        if (!ConfigurationSerializer::buildDocument(snapshot.config, document))
            return error(request, "500 Internal Server Error", "serialization_failed", "Configuration JSON unavailable");
        const auto size = measureJson(document);
        if (!body.reserve(size) || serializeJson(document, body) != size)
            return error(request, "500 Internal Server Error", "serialization_failed", "Configuration JSON unavailable");
#if defined(MATRIX_HTTP_HEAP_TRACE) && MATRIX_HTTP_HEAP_TRACE
        if (request->method == HTTP_GET)
            HTTP_HEAP_POINT("config", "encoded");
#endif
#ifdef WOKWI_SIMULATION
        static bool reported = false; // HTTP task only.
        logConfigurationHeapSample("HTTP config encoded", size, reported);
#endif
    }
    char tag[46];
    RestReadModel::etag(snapshot.revision, tag);
    httpd_resp_set_hdr(request, "ETag", tag);
    httpd_resp_set_hdr(request, "X-Config-Persistence", persistenceStatus(snapshot.persistence));
    httpd_resp_set_hdr(request, "X-Config-Restart-Required", snapshot.restartRequired ? "true" : "false");
    exchange.reset();
    return body.reply(request);
}

esp_err_t RestDevelopmentServer::respond(httpd_req_t* request, Route route)
{
    if (route == Route::Config)
        return respondConfig(request);
    if (route == Route::Unknown)
        return error(request, "404 Not Found", "not_found", "Unknown API endpoint");

    using Scheduler = OperationScheduler;
    Scheduler::Lease permit(*_scheduler, tryAcquire(Scheduler::Operation::RestRead,
        Scheduler::Priority::Normal, RestReadAdmissionMs));
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");
    if (!permit)
        return restReadBusy(request);

    JsonDocument document;
    auto root = document.to<JsonObject>();
    switch (route)
    {
        case Route::System:
        {
            const auto power = ::display.powerStatistics();
            const auto sampleUs = std::max(static_cast<uint64_t>(esp_timer_get_time()), power.lastAccountedUs);
            RestReadModel::system(root, _deviceName, MATRIX_FIRMWARE_VERSION "-" __DATE__ " " __TIME__, sampleUs / 1000,
                                  _address.load());
            auto matrixPower = root["matrixPower"].to<JsonObject>();
            if (power.valid)
            {
                const auto energy = static_cast<double>(power.energyThrough(sampleUs));
                const auto elapsedUs = sampleUs - power.firstRetirementUs;
                matrixPower["currentWatts"] = power.currentMilliwatts / 1000.0;
                matrixPower["totalEnergyWh"] = energy / 3.6e12;
                if (elapsedUs)
                    matrixPower["averageWatts"] = energy / static_cast<double>(elapsedUs) / 1000.0;
                else
                    matrixPower["averageWatts"] = nullptr;
            }
            else
            {
                matrixPower["currentWatts"] = nullptr;
                matrixPower["averageWatts"] = nullptr;
                matrixPower["totalEnergyWh"] = nullptr;
            }
            break;
        }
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
                RestReadModel::sensors(root, runtime, nowMs(), _configuration && _configuration->weatherEnabled());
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
            const auto sync = _dateTime->synchronization();
            auto ntp = root["ntp"].to<JsonObject>();
            ntp["status"] = sync.status;
            ntp["hasSynchronized"] = sync.count != 0;
            ntp["successfulSyncCount"] = sync.count;
            if (sync.count)
            {
                ntp["lastSuccessfulSyncUtc"] = sync.lastUtc;
                ntp["syncAgeMs"] = sync.ageMs;
            }
            else
            {
                ntp["lastSuccessfulSyncUtc"] = nullptr;
                ntp["syncAgeMs"] = nullptr;
            }
            if (sync.intervalMs)
                ntp["activeSyncIntervalMs"] = sync.intervalMs;
            else
                ntp["activeSyncIntervalMs"] = nullptr;

            const auto performance = ::display.displayStatistics();
            auto displayPerformance = root["displayPerformance"].to<JsonObject>();
            displayPerformance["targetFps"] = performance.targetFps;
            if (performance.ratesValid)
            {
                const auto sampleNowMs = nowMs();
                displayPerformance["renderingFps"] = performance.renderingFps;
                displayPerformance["transmissionFps"] = performance.completedFps;
                displayPerformance["measurementIntervalMs"] = performance.intervalMs;
                displayPerformance["sampleAgeMs"] = std::max(sampleNowMs, performance.sampleMs) -
                    performance.sampleMs;
            }
            else
            {
                displayPerformance["renderingFps"] = nullptr;
                displayPerformance["transmissionFps"] = nullptr;
                displayPerformance["measurementIntervalMs"] = nullptr;
                displayPerformance["sampleAgeMs"] = nullptr;
            }
            displayPerformance["acceptedTransmissions"] = performance.accepted;
            displayPerformance["completedTransmissions"] = performance.completed;
            displayPerformance["transmissionFailures"] = performance.failed;
            displayPerformance["transmissionTimeouts"] = performance.timedOut;

            const auto flash = _flashWriteCoordinator->statistics();
            auto flashProtection = root["flashProtection"].to<JsonObject>();
            flashProtection["successfulAcquisitions"] = flash.successfulAcquisitions;
            flashProtection["completedCycles"] = flash.completedCycles;
            flashProtection["acquisitionTimeouts"] = flash.acquisitionTimeouts;
            const double totalProtectedMs = flash.totalProtectedUs / 1000.0;
            flashProtection["totalProtectedMs"] = totalProtectedMs;
            if (flash.completedCycles)
            {
                flashProtection["averageProtectedMs"] = totalProtectedMs / flash.completedCycles;
                flashProtection["maxProtectedMs"] = flash.maxProtectedUs / 1000.0;
            }
            else
            {
                flashProtection["averageProtectedMs"] = nullptr;
                flashProtection["maxProtectedMs"] = nullptr;
            }

            ConfigurationManager::PersistenceDiagnostics persistence;
            if (_configuration && _configuration->copyPersistenceDiagnostics(persistence))
            {
                const auto& stats = persistence.statistics;
                auto configurationPersistence = root["configurationPersistence"].to<JsonObject>();
                configurationPersistence["status"] = persistenceStatus(persistence.status);
                configurationPersistence["savePending"] = persistence.savePending;
                configurationPersistence["saveAttempts"] = stats.saveAttempts;
                configurationPersistence["successfulSaves"] = stats.successfulSaves;
                configurationPersistence["failedSaves"] = stats.failedSaves;
                if (stats.successfulSaves || stats.failedSaves)
                {
                    configurationPersistence["lastSaveDurationMs"] = stats.lastSaveDurationMs;
                    configurationPersistence["averageSaveDurationMs"] = stats.averageSaveDurationMs;
                    configurationPersistence["maxSaveDurationMs"] = stats.maxSaveDurationMs;
                }
                else
                {
                    configurationPersistence["lastSaveDurationMs"] = nullptr;
                    configurationPersistence["averageSaveDurationMs"] = nullptr;
                    configurationPersistence["maxSaveDurationMs"] = nullptr;
                }
                if (stats.successfulSaves)
                    configurationPersistence["lastSuccessfulSaveAgeMs"] = stats.lastSuccessfulSaveAgeMs;
                else
                    configurationPersistence["lastSuccessfulSaveAgeMs"] = nullptr;
            }
            {
                const auto services = _weather->diagnostics();
                const auto& weather = services.weather;
                auto output = root["weather"].to<JsonObject>();
                output["status"] = weatherStatus(weather.status);
                output["retrievalAttempts"] = weather.retrievalAttempts;
                output["successfulRetrievals"] = weather.successfulRetrievals;
                output["failedRetrievals"] = weather.failedRetrievals;
                output["discardedRetrievals"] = weather.discardedRetrievals;
                setOptionalMs(output, "lastRetrievalDurationMs", weather.lastRetrievalDurationMs);
                setOptionalMs(output, "averageRetrievalDurationMs", weather.averageRetrievalDurationMs);
                setOptionalMs(output, "maxRetrievalDurationMs", weather.maxRetrievalDurationMs);
                setOptionalMs(output, "lastSuccessfulRetrievalAgeMs", weather.lastSuccessfulRetrievalAgeMs);
                setOptionalMs(output, "nextRetrievalInMs", weather.nextRetrievalInMs);

                const auto& location = services.location;
                output = root["locationResolution"].to<JsonObject>();
                output["status"] = locationStatus(location.status);
                output["resolved"] = location.resolved;
                output["resolutionAttempts"] = location.resolutionAttempts;
                output["successfulResolutions"] = location.successfulResolutions;
                output["failedResolutions"] = location.failedResolutions;
                output["discardedResolutions"] = location.discardedResolutions;
                setOptionalMs(output, "lastResolutionDurationMs", location.lastResolutionDurationMs);
            }
            {
                const auto scheduler = _scheduler->status();
                auto output = root["operationScheduler"].to<JsonObject>();
                if (scheduler.active.generation)
                    output["activeOperation"] = operationName(scheduler.activeOperation);
                else
                    output["activeOperation"] = nullptr;
                output["pendingCount"] = scheduler.pendingCount;
                output["completedLeases"] = scheduler.completed;
                output["deferredIntents"] = scheduler.deferred;
                output["cancelledIntents"] = scheduler.cancelled;
                output["maximumWaitMs"] = scheduler.maximumWaitMs;
                output["maximumHoldMs"] = scheduler.maximumHoldMs;
                setOptionalMs(output, "averageWaitMs", scheduler.averageWaitMs);
                setOptionalMs(output, "averageHoldMs", scheduler.averageHoldMs);
            }
            {
                const auto http = httpStatistics();
                auto output = root["http"].to<JsonObject>();
                output["totalRequests"] = http.totalRequests;
                output["restRequests"] = http.restRequests;
                output["assetRequests"] = http.assetRequests;
                output["clientErrorResponses"] = http.clientErrorResponses;
                output["serverErrorResponses"] = http.serverErrorResponses;
                output["schedulerBusyResponses"] = http.schedulerBusyResponses;
                output["authenticationFailures"] = http.authenticationFailures;
                setOptionalMs(output, "lastRequestDurationMs", http.lastRequestDurationMs);
                setOptionalMs(output, "averageRequestDurationMs", http.averageRequestDurationMs);
                setOptionalMs(output, "maxRequestDurationMs", http.maxRequestDurationMs);
            }
            break;
        }
        default:
            return error(request, "404 Not Found", "not_found", "Unknown API endpoint");
    }
    Body body(route == Route::Diagnostics ? 2560 : 2048);
    if (document.overflowed() || serializeJson(document, body) != measureJson(document))
        return error(request, "500 Internal Server Error", "serialization_failed", "Response JSON unavailable");
    HTTP_HEAP_POINT(httpHeapRoute(route), "encoded");
    return body.reply(request);
}
#endif
