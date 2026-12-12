#include "ProvisioningPortal.h"
#include "ProvisioningInput.h"
#include "WiFiService.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_http_server.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <esp_wifi_ap_get_sta_list.h>
#include <lwip/sockets.h>
#include <mbedtls/platform_util.h>

namespace
{
    const IPAddress ApAddress(192, 168, 4, 1);
    constexpr char Host[] = "192.168.4.1";
    constexpr char PortalUrl[] = "http://192.168.4.1/";

    struct CredentialRequest
    {
        char body[97]{};
        WiFiCredentials candidate{};

        ~CredentialRequest() { mbedtls_platform_zeroize(this, sizeof(*this)); }
    };

    bool associated(uint32_t networkAddress)
    {
        wifi_sta_list_t clients{};
        wifi_sta_mac_ip_list_t addresses{};
        if (esp_wifi_ap_get_sta_list(&clients) != ESP_OK ||
            esp_wifi_ap_get_sta_list_with_ip(&clients, &addresses) != ESP_OK)
            return false;
        for (int i = 0; i < addresses.num; ++i)
            if (addresses.sta[i].ip.addr == networkAddress)
                return true;
        return false;
    }

    bool bindToAccessPoint(int socket)
    {
        auto* interface = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
        ifreq device{};
        return interface && esp_netif_get_netif_impl_name(interface, device.ifr_name) == ESP_OK &&
               setsockopt(socket, SOL_SOCKET, SO_BINDTODEVICE, &device, sizeof(device)) == 0;
    }

    bool headerEquals(httpd_req_t* request, const char* name, const char* expected)
    {
        char value[48];
        return httpd_req_get_hdr_value_str(request, name, value, sizeof(value)) == ESP_OK &&
               std::strcmp(value, expected) == 0;
    }

    esp_err_t reply(httpd_req_t* request, const char* status, const char* body)
    {
        httpd_resp_set_status(request, status);
        httpd_resp_set_type(request, "text/plain");
        return httpd_resp_sendstr(request, body);
    }

    esp_err_t servePage(httpd_req_t* request)
    {
        File page = LittleFS.open("/web/provision.html.gz", FILE_READ);
        if (!page || page.isDirectory() || !page.size())
            return reply(request, "503 Service Unavailable", "Provisioning page unavailable");
        httpd_resp_set_type(request, "text/html; charset=utf-8");
        httpd_resp_set_hdr(request, "Content-Encoding", "gzip");
        char chunk[512];
        size_t remaining = page.size();
        while (remaining)
        {
            const size_t count = page.read(reinterpret_cast<uint8_t*>(chunk), std::min(remaining, sizeof(chunk)));
            if (!count || httpd_resp_send_chunk(request, chunk, count) != ESP_OK)
                return ESP_FAIL;
            remaining -= count;
        }
        return httpd_resp_send_chunk(request, nullptr, 0);
    }
}

bool ProvisioningPortal::start(WiFiService& service)
{
    ProvisioningAccess access{};
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK || !WiFi.mode(WIFI_STA))
        return false;
    std::snprintf(access.ssid, sizeof(access.ssid), "MatrixClock-%02X%02X", mac[4], mac[5]);
    constexpr char Alphabet[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    uint8_t random[12];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); ++i)
        access.password[i] = Alphabet[random[i] & 31];

    if (!WiFi.mode(WIFI_AP_STA) ||
        !WiFi.softAP(access.ssid, access.password, 1, false, 2, false, WIFI_AUTH_WPA2_PSK, WIFI_CIPHER_TYPE_CCMP) ||
        !WiFi.softAPConfig(ApAddress, ApAddress, IPAddress(255, 255, 255, 0), IPAddress(), ApAddress))
    {
        stop();
        return false;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(53);
    address.sin_addr.s_addr = htonl(ProvisioningInput::Address);
    _dns = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (_dns < 0 || !bindToAccessPoint(_dns) ||
        bind(_dns, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
    {
        stop();
        return false;
    }

    _service = &service;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0;
    config.task_priority = tskIDLE_PRIORITY + 1;
    config.stack_size = 6144;
    config.max_open_sockets = 2;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.lru_purge_enable = true;
    config.open_fn = [](httpd_handle_t, int fd) {
        return bindToAccessPoint(fd) ? ESP_OK : ESP_FAIL;
    };
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&_http, &config) != ESP_OK)
    {
        stop();
        return false;
    }
    for (const auto method : {HTTP_GET, HTTP_POST})
    {
        httpd_uri_t route{};
        route.uri = "/*";
        route.method = method;
        route.handler = handle;
        route.user_ctx = this;
        if (httpd_register_uri_handler(_http, &route) != ESP_OK)
        {
            stop();
            return false;
        }
    }
    const std::lock_guard<std::mutex> lock(_lock);
    access.address = ProvisioningInput::Address;
    _access = access;
    return true;
}

void ProvisioningPortal::stop()
{
    {
        const std::lock_guard<std::mutex> lock(_lock);
        _access = {};
    }
    clearScan();
    if (_http)
    {
        if (httpd_stop(_http) == ESP_OK)
            _http = nullptr;
        else
            Serial.println("[WIFI] Provisioning listener stop will retry");
    }
    if (_dns >= 0)
    {
        close(_dns);
        _dns = -1;
    }
    WiFi.softAPdisconnect(false);
    WiFi.mode(WIFI_STA);
}

void ProvisioningPortal::clearScan()
{
    const std::lock_guard<std::mutex> lock(_lock);
    if (_scan == Scan::Running)
    {
        esp_wifi_scan_stop();
        WiFi.scanDelete();
    }
    _scan = Scan::Idle;
    _count = 0;
    _networks = {};
}

void ProvisioningPortal::requestScan()
{
    const std::lock_guard<std::mutex> lock(_lock);
    if (_scan != Scan::Running)
        _scan = Scan::Requested;
}

void ProvisioningPortal::appendScan(JsonObject status) const
{
    const std::lock_guard<std::mutex> lock(_lock);
    status["scan"] = _scan == Scan::Running || _scan == Scan::Requested ? "running" :
                     _scan == Scan::Failed ? "failed" : "idle";
    auto networks = status["networks"].to<JsonArray>();
    for (size_t i = 0; i < _count; ++i)
    {
        const auto& entry = _networks[i];
        auto network = networks.add<JsonObject>();
        network["ssid"] = String(entry.ssid);
        network["rssi"] = entry.rssi;
        network["secured"] = entry.secured;
    }
}

bool ProvisioningPortal::copyAccess(ProvisioningAccess& access) const
{
    const std::lock_guard<std::mutex> lock(_lock);
    access = _access;
    return access.address != 0;
}

bool ProvisioningPortal::poll(bool canScan, bool candidatePending)
{
    pollDns();
    const std::lock_guard<std::mutex> lock(_lock);
    if (_scan == Scan::Requested)
    {
        _scan = Scan::Failed;
        if (canScan && !candidatePending && WiFi.scanNetworks(true, false, false, 120) == WIFI_SCAN_RUNNING)
            _scan = Scan::Running;
    }
    if (_scan != Scan::Running)
        return true;
    const int count = WiFi.scanComplete();
    if (count == WIFI_SCAN_RUNNING)
        return false;
    if (count < 0)
        esp_wifi_scan_stop();
    _count = 0;
    for (int i = 0; i < count && i <= UINT8_MAX && _count < MaxNetworks; ++i)
    {
        const auto ssid = WiFi.SSID(i);
        if (!ssid.length() || ssid.length() > 32)
            continue;
        auto& entry = _networks[_count++];
        std::strcpy(entry.ssid, ssid.c_str());
        entry.rssi = WiFi.RSSI(i);
        entry.secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    }
    _scan = count < 0 ? Scan::Failed : Scan::Ready;
    WiFi.scanDelete();
    return true;
}

void ProvisioningPortal::pollDns()
{
    if (_dns < 0)
        return;

    uint8_t packet[512];
    sockaddr_in peer{};
    socklen_t peerSize = sizeof(peer);
    const int size = recvfrom(_dns, packet, sizeof(packet) - 16, MSG_DONTWAIT,
                              reinterpret_cast<sockaddr*>(&peer), &peerSize);
    if (size < 17 || packet[2] & 0xf8 || packet[4] != 0 || packet[5] != 1 ||
        !associated(peer.sin_addr.s_addr))
        return;

    int end = 12;
    while (end < size && packet[end])
    {
        if (packet[end] > 63)
            return;
        end += packet[end] + 1;
    }
    if (end > 267 || end + 5 > size)
        return;
    const bool ipv4 = packet[end + 1] == 0 && packet[end + 2] == 1 &&
                      packet[end + 3] == 0 && packet[end + 4] == 1;
    end += 5;
    packet[2] = 0x81;
    packet[3] = 0x80;
    std::memset(packet + 6, 0, 6);
    if (ipv4)
    {
        packet[7] = 1;
        constexpr uint8_t answer[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, 192, 168, 4, 1};
        std::memcpy(packet + end, answer, sizeof(answer));
        end += sizeof(answer);
    }
    sendto(_dns, packet, end, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&peer), peerSize);
}

int ProvisioningPortal::handle(httpd_req* request)
{
    return static_cast<ProvisioningPortal*>(request->user_ctx)->dispatch(request);
}

int ProvisioningPortal::dispatch(httpd_req* request)
{
    sockaddr_in local{}, peer{};
    socklen_t localSize = sizeof(local), peerSize = sizeof(peer);
    const auto fd = httpd_req_to_sockfd(request);
    using Phase = WiFiService::Provisioning;
    const auto phase = _service->provisioning();
    {
        const std::lock_guard<std::mutex> lock(_lock);
        if (!_access.address || phase == Phase::Inactive || phase == Phase::Requested)
            return reply(request, "403 Forbidden", "Provisioning inactive");
    }
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&local), &localSize) != 0 ||
        getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &peerSize) != 0 ||
        local.sin_family != AF_INET || peer.sin_family != AF_INET ||
        !ProvisioningInput::acceptsPeer(ntohl(local.sin_addr.s_addr), ntohl(peer.sin_addr.s_addr),
                                       associated(peer.sin_addr.s_addr)))
        return reply(request, "403 Forbidden", "Provisioning interface required");

    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(request, "Content-Security-Policy",
                      "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                      "connect-src 'self'; form-action 'none'; frame-ancestors 'none'; base-uri 'none'");
    const bool direct = headerEquals(request, "Host", Host) || headerEquals(request, "Host", "192.168.4.1:80");
    const char* path = request->uri;
    if (std::strncmp(path, "/api/", 5) == 0)
        return reply(request, "404 Not Found", "Not found");
    if (request->method == HTTP_GET && (!direct || std::strncmp(path, "/setup/", 7) != 0))
    {
        if (direct && std::strcmp(path, "/") == 0)
        {
            _service->touchProvisioning();
            return servePage(request);
        }
        httpd_resp_set_hdr(request, "Location", PortalUrl);
        return reply(request, "302 Found", "Open the provisioning page");
    }
    if (!direct)
        return reply(request, "403 Forbidden", "Use the provisioning address");

    if (request->method == HTTP_GET && std::strcmp(path, "/setup/status") == 0)
    {
        JsonDocument status;
        status["state"] = phase == Phase::Succeeded ? "success" :
                          phase == Phase::Verifying || phase == Phase::Verified || _service->candidateQueued()
                              ? "connecting" : phase == Phase::Failed ? "failed" : "ready";
        if (phase == Phase::Failed)
            status["message"] = _service->candidateFailure() == WiFiService::CandidateFailure::Persistence
                ? "Connected, but the settings could not be saved. Please retry."
                : "Connection failed. Check the network name and password, then retry.";
        if (phase == Phase::Succeeded)
        {
            const auto address = _service->provisionedAddress();
            char text[16];
            std::snprintf(text, sizeof(text), "%u.%u.%u.%u", unsigned(address >> 24),
                          unsigned(address >> 16 & 255), unsigned(address >> 8 & 255), unsigned(address & 255));
            status["ip"] = static_cast<const char*>(text);
            String payload;
            serializeJson(status, payload);
            httpd_resp_set_type(request, "application/json");
            return httpd_resp_send(request, payload.c_str(), payload.length());
        }
        appendScan(status.as<JsonObject>());
        String payload;
        serializeJson(status, payload);
        httpd_resp_set_type(request, "application/json");
        return httpd_resp_send(request, payload.c_str(), payload.length());
    }
    if (request->method != HTTP_POST)
        return reply(request, "404 Not Found", "Not found");
    if (!headerEquals(request, "X-Provisioning", "1"))
        return reply(request, "403 Forbidden", "Provisioning request header required");
    if (std::strcmp(path, "/setup/cancel") == 0 && !request->content_len)
        return _service->cancelProvisioning() ? reply(request, "202 Accepted", "Cancelled") :
                                               reply(request, "409 Conflict", "Session ending");
    if (std::strcmp(path, "/setup/scan") == 0 && !request->content_len)
    {
        if (!_service->touchProvisioning())
            return reply(request, "409 Conflict", "Connection in progress");
        requestScan();
        return reply(request, "202 Accepted", "Scan requested");
    }
    if (std::strcmp(path, "/setup/connect") != 0)
        return reply(request, "404 Not Found", "Not found");
    CredentialRequest input;
    if (request->content_len < 2 || request->content_len > sizeof(input.body) ||
        !headerEquals(request, "Content-Type", "application/octet-stream"))
        return reply(request, "400 Bad Request", "Invalid credential request");
    size_t received = 0;
    const auto deadline = esp_timer_get_time() + 2000000;
    while (received < request->content_len)
    {
        const int count = httpd_req_recv(request, input.body + received, request->content_len - received);
        if (count <= 0 || esp_timer_get_time() >= deadline)
            return ESP_FAIL;
        received += count;
    }
    const size_t ssidSize = static_cast<uint8_t>(input.body[0]);
    if (ssidSize >= received ||
        !ProvisioningInput::copy(input.body + 1, ssidSize, input.body + 1 + ssidSize,
                                 received - 1 - ssidSize, input.candidate))
        return reply(request, "400 Bad Request", "SSID must be 1–32 bytes and password at most 64 bytes");
    return _service->submitCandidate(input.candidate) ? reply(request, "202 Accepted", "Verification started") :
                                                       reply(request, "409 Conflict", "Connection in progress");
}
