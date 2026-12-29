#pragma once

#include "RestDevelopment.h"
#if MATRIX_CLOCK_HTTP

#include "RestReadModel.h"
#include "../config/ConfigurationMailbox.h"
#include <atomic>
#include <optional>
#include <esp_http_server.h>

class CredentialStorage;
class DateTimeService;
class WeatherService;
class ConfigurationManager;
class WiFiService;
class SettingsMailbox;
class FlashWriteCoordinator;
namespace WebAssets { struct Asset; }

class RestDevelopmentServer
{
    struct RequestCounts
    {
        uint32_t totalRequests = 0;
        uint32_t restRequests = 0;
        uint32_t assetRequests = 0;
        uint32_t clientErrorResponses = 0;
        uint32_t serverErrorResponses = 0;
        uint32_t schedulerBusyResponses = 0;
        uint32_t authenticationFailures = 0;
    };

public:
    struct HttpStatistics : RequestCounts
    {
        std::optional<uint64_t> lastRequestDurationMs;
        std::optional<uint64_t> averageRequestDurationMs;
        std::optional<uint64_t> maxRequestDurationMs;
    };

    HttpStatistics httpStatistics() const;

    void initialize(const ApplicationConfig& config, const CredentialStorage& credentials,
                    const ConfigurationManager& configuration, const DateTimeService& dateTime,
                    const WeatherService& weather,
                    WiFiService& wifi, SettingsMailbox& settings, OperationScheduler& scheduler,
                    const FlashWriteCoordinator& flashWriteCoordinator);
    void permit(bool permitted) { _permitted.store(permitted); }
    void updateNetwork(uint32_t address, uint64_t now);
    bool needsRuntime() const { return _serving.load(); }
    void publishRuntime(const RestReadModel::Runtime& runtime);
    void publishStorage(size_t total, size_t used);
    void publishStack(uint32_t display, uint32_t weather);

private:
    class RequestStatisticsScope;
    static esp_err_t handle(httpd_req_t* request);
    static esp_err_t routeError(httpd_req_t* request, httpd_err_code_t error);
    esp_err_t dispatch(httpd_req_t* request, bool registeredRoute);
    esp_err_t sendAsset(httpd_req_t* request, const WebAssets::Asset& asset);
    esp_err_t respond(httpd_req_t* request, RestReadModel::Route route);
    esp_err_t respondConfig(httpd_req_t* request);
    esp_err_t respondMutationStatus(httpd_req_t* request);
    esp_err_t mutate(httpd_req_t* request);
    esp_err_t network(httpd_req_t* request);
    esp_err_t respondSnapshot(httpd_req_t* request, ConfigurationMailbox::Request snapshot);
    esp_err_t exchange(httpd_req_t* request, ConfigurationMailbox::Request command,
                       bool password);

    OperationScheduler::PermitToken tryAcquire(OperationScheduler::Operation operation,
                                               OperationScheduler::Priority priority,
                                               unsigned budgetMs);

    OperationScheduler* _scheduler = nullptr;
    const DateTimeService* _dateTime = nullptr;
    const WeatherService* _weather = nullptr;
    const FlashWriteCoordinator* _flashWriteCoordinator = nullptr;
    const ConfigurationManager* _configuration = nullptr;
    const CredentialStorage* _credentials = nullptr; // Published before listener startup.
    WiFiService* _wifi = nullptr;
    SettingsMailbox* _settings = nullptr;
    std::atomic<bool> _wifiReservation{false};
    std::atomic<bool> _mdnsReady{false};
    uint32_t _mdnsAddress = 0;
    char _hostname[17]{};
    unsigned _consecutiveFailures = 0; // HTTP task only.
    uint64_t _retryAuthenticationAt = 0;

    std::atomic<bool> _permitted{false}, _serving{false};
    std::atomic<uint32_t> _address{0}, _displayStack{0}, _weatherStack{0};
    httpd_handle_t _server = nullptr; // WiFiService task only.
    uint64_t _nextAttempt = 0;
    bool _retrying = false;
    mutable portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    RestReadModel::Runtime _runtime;
    size_t _storageTotal = 0, _storageUsed = 0;
    char _deviceName[ConfigurationLimits::MaxDeviceNameLength + 1]{};
    RequestCounts _httpCounts;
    uint64_t _completedRequests = 0;
    uint64_t _totalRequestDurationUs = 0;
    uint64_t _lastRequestDurationUs = 0;
    uint64_t _maxRequestDurationUs = 0;
};

extern RestDevelopmentServer restDevelopmentServer;
#endif
