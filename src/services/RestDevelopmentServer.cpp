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
#include "RestBasicAuth.h"
#include "RestRuntimeCommand.h"
#include "WebAssets.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <strings.h>
#include <sys/socket.h>
#include "../config/ConfigurationMailbox.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationManager.h"
#include "../config/ConfigurationHeapDiagnostics.h"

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

    constexpr char PasswordPath[] = "/api/v1/system/password";
    constexpr char NetworkPath[] = "/api/v1/system/network";
    constexpr char ScanPath[] = "/api/v1/system/network/scan";
    constexpr char ConnectPath[] = "/api/v1/system/network/connect";

    esp_err_t sendAsset(httpd_req_t* request, const WebAssets::Asset& asset)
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
            httpd_resp_set_status(request, "406 Not Acceptable");
            httpd_resp_set_hdr(request, "Cache-Control", "no-store");
            httpd_resp_set_hdr(request, "Connection", "close");
            return httpd_resp_send(request, nullptr, 0);
        }

        if (!LittleFS.exists(asset.file))
            return error(request, "404 Not Found", "not_found", "Web asset unavailable");

        auto file = LittleFS.open(asset.file, FILE_READ);
        if (!file || file.isDirectory() || !file.size())
            return error(request, "500 Internal Server Error", "unavailable", "Web asset unreadable");

        struct Chunk { unsigned char bytes[WebAssets::ChunkBytes]; };
        auto buffer = std::unique_ptr<Chunk>(new (std::nothrow) Chunk);
        if (!buffer)
            return error(request, "503 Service Unavailable", "unavailable", "Web response buffer unavailable");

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

    bool readBody(httpd_req_t* request, char* bytes, size_t size, unsigned budgetMs = 5000)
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

    struct RequestReader
    {
        const char* cursor;
        const char* end;

        int read() { return cursor == end ? -1 : static_cast<unsigned char>(*cursor++); }
        size_t readBytes(char* output, size_t size)
        {
            const size_t available = std::min(size, static_cast<size_t>(end - cursor));
            std::memcpy(output, cursor, available);
            cursor += available;
            return available;
        }
    };

    bool whitespace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

    bool strictJsonTokens(const char* cursor, const char* end, size_t& members)
    {
        // ArduinoJson accepts some JavaScript extensions. Restrict token
        // spelling here and leave structure and decoding to ArduinoJson.
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        char previous = 0;
        while (cursor != end)
        {
            const char c = *cursor++;
            if (whitespace(c))
                continue;
            if (c == '"')
            {
                bool closed = false;
                while (cursor != end)
                {
                    const char value = *cursor++;
                    if (value == '"')
                    {
                        closed = true;
                        break;
                    }
                    if (static_cast<unsigned char>(value) < 32)
                        return false;
                    if (value == 92)
                    {
                        if (cursor == end || !*cursor || !std::strchr("\"\\/bfnrtu", *cursor++))
                            return false;
                        if (cursor[-1] == 'u')
                        {
                            for (unsigned i = 0; i < 4; ++i)
                                if (cursor == end || !std::isxdigit(static_cast<unsigned char>(*cursor++)))
                                    return false;
                        }
                    }
                }
                if (!closed)
                    return false;
            }
            else if (c == '-' || digit(c))
            {
                const char* number = cursor - 1 + (c == '-');
                if (number == end || !digit(*number))
                    return false;
                cursor = number + 1;
                if (*number != '0')
                    while (cursor != end && digit(*cursor)) ++cursor;
                if (cursor != end && *cursor == '.')
                {
                    if (++cursor == end || !digit(*cursor))
                        return false;
                    while (cursor != end && digit(*cursor)) ++cursor;
                }
                if (cursor != end && (*cursor == 'e' || *cursor == 'E'))
                {
                    ++cursor;
                    if (cursor != end && (*cursor == '+' || *cursor == '-')) ++cursor;
                    if (cursor == end || !digit(*cursor))
                        return false;
                    while (cursor != end && digit(*cursor)) ++cursor;
                }
                if (cursor != end && !whitespace(*cursor) && !std::strchr(",]}", *cursor))
                    return false;
            }
            else if (const char* literal = c == 't' ? "rue" : c == 'f' ? "alse" : c == 'n' ? "ull" : nullptr)
            {
                const auto size = std::strlen(literal);
                if (static_cast<size_t>(end - cursor) < size || std::memcmp(cursor, literal, size))
                    return false;
                cursor += size;
            }
            else if ((c == ':' && previous != '"') ||
                     ((c == '}' || c == ']') && previous == ',') ||
                     !c || !std::strchr("{}[],:", c))
                return false;
            if (c == ':')
                ++members;
            previous = c;
        }
        return true;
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

void RestDevelopmentServer::initialize(const ApplicationConfig& config, const CredentialStorage& credentials,
                                       const ConfigurationManager& configuration, const DateTimeService& dateTime,
                                       WiFiService& wifi, SettingsMailbox& settings)
{
    _dateTime = &dateTime;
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
    const bool allowed = address && _permitted.load();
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
    config.max_uri_handlers = 13 + sizeof(WebAssets::Files) / sizeof(*WebAssets::Files);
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
        rejectMutation(request, "401 Unauthorized", "unauthorized", "Valid administrator credentials required");
        result = ESP_FAIL;
    }
    else
    {
        _consecutiveFailures = 0;
        const auto route = RestReadModel::route(request->uri);
        const auto* asset = WebAssets::find(request->uri);
        const bool networkRead = RestRequestPath::matches(request->uri, NetworkPath);
        const bool networkWrite = RestRequestPath::matches(request->uri, ScanPath) ||
                                  RestRequestPath::matches(request->uri, ConnectPath);
        const bool postPath = RestRequestPath::matches(request->uri, PasswordPath) ||
            RestRuntimeCommand::route(request->uri) != RestRuntimeCommand::Route::None || networkWrite;
        if (route == Route::Unknown && !postPath && !asset && !networkRead)
            result = error(request, "404 Not Found", "not_found", "Unknown API endpoint");
        else if (!registeredRoute)
        {
            httpd_resp_set_hdr(request, "Allow", postPath ? "POST" : route == Route::Config ? "GET, PATCH" : "GET");
            result = error(request, "405 Method Not Allowed", "method_not_allowed", "Method is unavailable for this endpoint");
        }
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
    if (!_serving.load() || !_permitted.load() || !_configuration ||
        !_configuration->copySnapshot(exchange->data.emplace<ConfigurationSnapshot>()))
        return error(request, "503 Service Unavailable", "unavailable", "Configuration snapshot unavailable");
    return respondSnapshot(request, std::move(exchange));
}

esp_err_t RestDevelopmentServer::network(httpd_req_t* request)
{
    if (request->method == HTTP_GET)
    {
        if (request->content_len)
            return rejectMutation(request, "400 Bad Request", "invalid_request", "GET requires an empty body");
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
        String encoded;
        serializeJson(document, encoded);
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
        httpd_resp_set_status(request, "202 Accepted");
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
    httpd_resp_set_status(request, "202 Accepted");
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
    if (request->content_len > (patch ? 4096U : 256U))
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
    }

    ConfigurationMailbox::Request command;
    {
        RequestBody body{std::unique_ptr<char[]>(new (std::nothrow) char[request->content_len]),
                         request->content_len, password};
        if (!body.bytes)
            return error(request, "503 Service Unavailable", "unavailable", "Request storage unavailable");
        if (!readBody(request, body.bytes.get(), body.size))
            return error(request, "400 Bad Request", "invalid_request", "Request body incomplete");

        RequestReader reader{body.bytes.get(), body.bytes.get() + body.size};
        size_t members = 0;
        if (!strictJsonTokens(reader.cursor, reader.end, members))
            return error(request, "400 Bad Request", "invalid_request", "Malformed JSON");
        JsonDocument document;
        const auto parsed = deserializeJson(document, reader, DeserializationOption::NestingLimit(12));
        if (parsed == DeserializationError::NoMemory)
            return error(request, "503 Service Unavailable", "unavailable", "Request storage unavailable");
        while (reader.cursor != reader.end && whitespace(*reader.cursor))
            ++reader.cursor;
        if (parsed || reader.cursor != reader.end || !document.is<JsonObject>())
            return error(request, "400 Bad Request", "invalid_request", "A complete JSON object is required");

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
        else if (patch)
        {
            command->expected = revision;
            command->data.emplace<JsonDocument>(std::move(document));
        }
        else
        {
            using Command = RestRuntimeCommand::Route;
            if (members != 1 || !RestRuntimeCommand::valid(runtime, document.as<JsonObjectConst>()))
                return error(request, "422 Unprocessable Entity", "validation_failed", "Invalid runtime command");
            if (runtime == Command::Navigation)
                command->data.emplace<DisplayNavigation>();
            else
                command->data.emplace<SystemOperation>(runtime == Command::Restart ?
                    SystemOperation::Restart : SystemOperation::FactoryReset);
        }
    }
    return exchange(request, std::move(command), password);
}

esp_err_t RestDevelopmentServer::exchange(httpd_req_t* request, ConfigurationMailbox::Request exchange, bool password)
{
    if (!_serving.load() || !_permitted.load())
        return error(request, "503 Service Unavailable", "unavailable", "Server is stopping");
    if (auto* change = std::get_if<AdministratorPasswordChange>(&exchange->data))
        change->submittedUs = esp_timer_get_time();
    const bool system = std::holds_alternative<SystemOperation>(exchange->data);
    const bool navigation = std::holds_alternative<DisplayNavigation>(exchange->data);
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
        (exchange->result == Update::ResetPending && (system || navigation)))
        return error(request, "409 Conflict", "operation_conflict", "Runtime command unavailable in the current state");
    if (exchange->result == Update::RevisionConflict)
        return error(request, "412 Precondition Failed", "revision_mismatch", "Configuration revision changed");
    if (exchange->result == Update::ValidationFailed)
        return error(request, "422 Unprocessable Entity", "validation_failed", "Configuration patch rejected");
    if (exchange->result == Update::PersistenceFailed && password)
        return error(request, "500 Internal Server Error", "persistence_failed", "Password could not be saved");
    if (exchange->result == Update::PersistenceFailed && system)
        return error(request, "500 Internal Server Error", "persistence_failed", "System command could not be prepared");
    if (exchange->result != Update::Success)
        return error(request, "503 Service Unavailable", "unavailable", "Owner operation unavailable");
    if (password)
    {
        httpd_resp_set_status(request, "204 No Content");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        httpd_resp_set_hdr(request, "Connection", "close");
        return httpd_resp_send(request, nullptr, 0);
    }
    if (system)
    {
        char body[80];
        const auto size = std::snprintf(body, sizeof(body), "{\"operationId\":%llu,\"status\":\"accepted\"}",
            static_cast<unsigned long long>(id));
        httpd_resp_set_status(request, "202 Accepted");
        const auto sent = send(request, body, static_cast<size_t>(size));
        configurationMailbox.finishResponse(id, sent == ESP_OK);
        return sent;
    }
    if (navigation)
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

esp_err_t RestDevelopmentServer::respondSnapshot(httpd_req_t* request, ConfigurationMailbox::Request exchange)
{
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
#ifdef WOKWI_SIMULATION
        static bool reported = false; // HTTP task only.
        logConfigurationHeapSample("HTTP config encoded", size, reported);
#endif
    }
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
            RestReadModel::system(root, _deviceName, "step-33.4.3-" __DATE__ " " __TIME__, nowMs(), _address.load());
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
                RestReadModel::sensors(root, runtime, nowMs(), runtime.policy.weatherEnabled);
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
