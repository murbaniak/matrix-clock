#include "HttpsJson.h"
#include "../diagnostics/StartupHeapTrace.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <new>
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
#include <esp_heap_caps.h>
#include <cstdio>
#endif

namespace
{
    // ISRG Roots X1, YE and YR from https://letsencrypt.org/certificates/.
    // The direct YE and YR anchors avoid extra cross-signature verification.
    constexpr char Root[] = R"PEM(-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIB2TCCAWCgAwIBAgIRAKQCa6LvbHwg1AR+XmWmk4AwCgYIKoZIzj0EAwMwLjEL
MAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWUUwHhcN
MjUwOTAzMDAwMDAwWhcNNDUwOTAyMjM1OTU5WjAuMQswCQYDVQQGEwJVUzENMAsG
A1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZRTB2MBAGByqGSM49AgEGBSuBBAAi
A2IABDwS/6vhrcVqcbBo+wgdI3fwn9x7DNJJOY/lTOti0vkwuRN87RhEhTH17E7X
yFjWsPYhIPt/wzOqxTd2b+4ZJNy9ID04YywF9U5zasDVyGSNErVNtz8uSGh5izW8
7j77GaNCMEAwDgYDVR0PAQH/BAQDAgEGMA8GA1UdEwEB/wQFMAMBAf8wHQYDVR0O
BBYEFKPIJlqOoUzQNWP8myPIOq5W809WMAoGCCqGSM49BAMDA2cAMGQCMHhMr8N9
LdL1VQKs9BdV81r76eXRB6mtjuNjzk6/lBsPNToWLTDzGYgtQKO1jl63uAIwGV7m
onyF377c+MM1oqVNs17sgu7F9YKZwgLmVbeOMDbKAXHtKMDLbiGllCcs8f47
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFKTCCAxGgAwIBAgIRAOxGNJNgz0sP+KmC2Tqpyj0wDQYJKoZIhvcNAQELBQAw
LjELMAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWVIw
HhcNMjUwOTAzMDAwMDAwWhcNNDUwOTAyMjM1OTU5WjAuMQswCQYDVQQGEwJVUzEN
MAsGA1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZUjCCAiIwDQYJKoZIhvcNAQEB
BQADggIPADCCAgoCggIBANvGJnN78CTJdWL3+eGfsLN5TrNBJs+VH9hRXqRbwxu9
sGNiB0BD1fcOxbSUQCJIM1xE13Db+5Cw1w0s0EBYsvuIP/6joF0w8cuImbgR1OGg
YbSQ4OpzI+DG8SGuTlcE873OCS+kh3srlo6vl43M5OJg4Aeo1sfHp6kTJDoIiFBN
JAY+OKfX/FUvYKuhjT+no49lmqmupSBI5PkBQiqrEGtWU5uxU/cQWHGu8jSjFBzn
ZqvbNPLMXMLFxCb3WTfrJBXXjqvWG+v4bjzxjjeAtOlU7qarRDvNOyAuQYLln904
M+faKx8hnLCpJ15ZqaEgcNlY+9MMWcC5yvL2A2j3l9+2buggZX+dOE91zYmIdawT
vSZuVvlbRrAlLxIB6pwMBjneXCjYQ8+3BCCjssbSNpZU3hTcBDdhfAlEDlYr6pEa
tnMdmDT5BqnKC92bd0EhM1fbLHioLccLCuievT8ZkPhZrq7Mii7gNXAcUEAR8+lz
Yal+9zTg7C5DALyVOeG/CqfRAMn1KSHCR0NSA6P8tn/mGRlnCct5rtVCLnVySVpU
6H1qGg3DgTOuskf8eahTMiYbI5ezPJmO5ertalskQ1utp74+eDy92PI4ftHKTbq9
IWhH4YZKh3WnJEIt+oQvlYZbY8tpEroKrFB6PFGzrJIDRyts4HqvuH52RFj2zv/B
AgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8EBTADAQH/MB0GA1Ud
DgQWBBTe51tg0CJtQCh9Pw0B/qS1UrRRlDANBgkqhkiG9w0BAQsFAAOCAgEAWHnf
713Bdkq7t5yN2dNIgQakUb94X9WuyhMEHHkgx4oDpSUlnG0w4g94MoqaEUE31ZjR
LU7L5LD1g9ujFHTQu8AD215AHMVQFbm6j8hQxdXHAzDajFNQnOlDJrLjzIx176oy
AjvUtejZx2NNmdb5fd0WGVGsCdoAJ3N8ozo7ajE8t6vfxStZb4BQ9WYJGHUDrv2N
i5tJF6CNiPnlzs3BUfECRbE4JSk+jvy8+VoGiFE8qsH/j78x2fjgQhAQFV7P7Zxy
dBTZ1wEkNpZNW2qnaK1SKBLa+xf6E06YRIq5uaI+HWH8SY1y5VbRgzq40EKg3yxP
06fz+uYAUIFJoLNfhwRCc3Q6pQVuMX3yAjHAes4gk4moGcLQ5p7HAh39yeylZc1J
41sx/jKwLIkPE6Rr1Nf4pxdsxf9SA4yOEiAkDgq04DVxn8hgYFdUtBCuiuVC2heA
EiqVEa+8QZjuw8Gj0EbHXcRd1nInvGqRS1o9Is7YBdQN57X1AYveGBNNqjICSb7c
awuw1EawTDrs13VUlJVEsbQ0/O/1aaV73mCdOQ8azqL2KTv1Ewu1xbquE2S+kdQU
To9TUwat3wUA6cwXh1EfpS/3fJ0aGah5hdpRyoCLDlsSn8tkrjMfFFX0viC+GxHc
sI1ANRYvqSFC2X1VRZfDg+wD6E21BccmifG4yWc=
-----END CERTIFICATE-----
)PEM";
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    void logHttpsHeap(const char* phase, int length = -1, int allocated = -1, int received = -1)
    {
        constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        char record[224];
        const int size = std::snprintf(record, sizeof(record),
            "[HTTPS-HEAP] phase=%s free=%zu min=%zu largest=%zu contentLength=%d allocated=%d received=%d\r\n",
            phase, heap_caps_get_free_size(caps), heap_caps_get_minimum_free_size(caps),
            heap_caps_get_largest_free_block(caps), length, allocated, received);
        if (size > 0 && static_cast<size_t>(size) < sizeof(record))
            Serial.write(reinterpret_cast<const uint8_t*>(record), static_cast<size_t>(size));
    }
#endif

    int64_t utcSeconds(const struct tm& date)
    {
        constexpr int daysBeforeMonth[] = {0,31,59,90,120,151,181,212,243,273,304,334};
        const int year = date.tm_year + 1900;
        const int previousYear = year - 1;
        const int leapDays = previousYear / 4 - previousYear / 100 + previousYear / 400 - 477;
        const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        const int days = (year - 1970) * 365 + leapDays + daysBeforeMonth[date.tm_mon] +
                         date.tm_mday - 1 + (leap && date.tm_mon > 1 ? 1 : 0);
        return static_cast<int64_t>(days) * 86400 + date.tm_hour * 3600 +
               date.tm_min * 60 + date.tm_sec;
    }

    uint32_t parseRetryAfter(const String& header, int status)
    {
        if (!header.length())
            return status == 429 ? 3600000 : 0;

        constexpr uint64_t MaxSeconds = UINT32_MAX / 1000;
        const char* value = header.c_str();
        char* end = nullptr;
        if (*value >= '0' && *value <= '9')
        {
            const auto seconds = std::strtoull(value, &end, 10);
            if (end && *end == '\0')
                return std::min<uint64_t>(seconds, MaxSeconds) * 1000;
        }

        struct tm date{};
        const char* rest = strptime(value, "%a, %d %b %Y %H:%M:%S GMT", &date);
        if (rest && *rest == '\0')
        {
            const int64_t seconds = utcSeconds(date) - time(nullptr);
            return std::min<uint64_t>(std::max<int64_t>(0, seconds), MaxSeconds) * 1000;
        }
        return 3600000;
    }
}

FetchResult fetchOpenMeteoJson(
    const char* url, uint32_t timeoutMs, std::size_t maxBodyBytes, JsonDocument& document)
{
#ifdef MATRIX_STARTUP_HEAP_TRACE
    // Declared before the clients so cleanup is sampled after their destruction.
    struct FirstRequestTrace
    {
        bool enabled;
        ~FirstRequestTrace() { if (enabled) StartupHeap::point("https.first.transport.cleaned"); }
    };
    static bool traceStarted = false; // Weather task owns both callers.
    const FirstRequestTrace trace{!traceStarted};
    traceStarted = true;
    if (trace.enabled)
        StartupHeap::point("https.first.transport.before");
#endif
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    logHttpsHeap("before_clients");
#endif
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    // Construct before body so the checkpoint runs after its destruction.
    struct BodyCleanupTrace
    {
        int length = -1;
        int allocated = -1;
        int received = 0;
        ~BodyCleanupTrace()
        {
            if (allocated >= 0)
                logHttpsHeap("body_destroyed", length, allocated, received);
        }
    } bodyTrace;
#endif
    std::unique_ptr<char[]> body;
    size_t used = 0;
    {
        NetworkClientSecure tls;
        tls.setCACert(Root);
        const unsigned long handshakeSeconds = (timeoutMs + 999) / 1000;
#ifdef WOKWI_SIMULATION
        // Software P-384 verification takes much longer on the emulated CPU.
        tls.setHandshakeTimeout(std::max(handshakeSeconds, 60UL));
#else
        tls.setHandshakeTimeout(handshakeSeconds);
#endif

        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(timeoutMs);
        http.setTimeout(timeoutMs);
        if (!http.begin(tls, url))
            return {FetchStatus::Retry};

        const char* headers[] = {"Retry-After", "Transfer-Encoding"};
        http.collectHeaders(headers, 2);
        const int status = http.GET();
#ifdef MATRIX_STARTUP_HEAP_TRACE
        if (trace.enabled)
            StartupHeap::point("https.first.headers.returned");
#endif
        if (status != HTTP_CODE_OK)
        {
            const uint32_t delayMs = parseRetryAfter(http.header("Retry-After"), status);
            const bool transient = status < 0 || status == 408 ||
                status == 429 || status >= 500;
            return {transient ? FetchStatus::Retry : FetchStatus::InvalidResponse,
                    delayMs, status};
        }

        const int length = http.getSize();
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
        logHttpsHeap("headers", length);
#endif
        if (length == 0 || (length > 0 && static_cast<size_t>(length) > maxBodyBytes) ||
            http.header("Transfer-Encoding").length())
        {
            return {FetchStatus::InvalidResponse};
        }

        const size_t target = length < 0 ? maxBodyBytes + 1 : static_cast<size_t>(length);
        body.reset(new (std::nothrow) char[target]);
        if (!body)
            return {FetchStatus::Retry};
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
        bodyTrace.length = length;
        bodyTrace.allocated = static_cast<int>(target);
        logHttpsHeap("body_allocated", length, bodyTrace.allocated, 0);
#endif

        auto& stream = http.getStream();
        const uint32_t started = millis();
        while (used < target && millis() - started < timeoutMs)
        {
            const int available = stream.available();
            if (available > 0)
            {
                const int count = stream.read(
                    reinterpret_cast<uint8_t*>(body.get()) + used,
                    std::min(target - used, static_cast<size_t>(available)));
                if (count > 0)
                    used += count;
            }
            else if (!stream.connected())
            {
                break;
            }
            else
            {
                delay(10);
            }
        }

#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
        bodyTrace.received = static_cast<int>(used);
#endif
        if (used > maxBodyBytes)
            return {FetchStatus::InvalidResponse};
        if (length >= 0 ? used != target : stream.connected())
            return {FetchStatus::Retry};

#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
        logHttpsHeap("body_read", length, bodyTrace.allocated, bodyTrace.received);
#endif
        http.end();
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
        logHttpsHeap("http_ended", length, bodyTrace.allocated, bodyTrace.received);
#endif
    }
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    logHttpsHeap("clients_destroyed", bodyTrace.length, bodyTrace.allocated, bodyTrace.received);
#endif
    const auto error = deserializeJson(
        document, static_cast<const char*>(body.get()), used,
        DeserializationOption::NestingLimit(8));
#if defined(MATRIX_OPERATION_HEAP_TRACE) && MATRIX_OPERATION_HEAP_TRACE
    logHttpsHeap("json_parsed", bodyTrace.length, bodyTrace.allocated, bodyTrace.received);
#endif
    if (error == DeserializationError::NoMemory)
        return {FetchStatus::Retry};
    return {error ? FetchStatus::InvalidResponse : FetchStatus::Success};
}
