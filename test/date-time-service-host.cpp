#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "src/services/DateTimeService.h"
#include "src/app/AppEvents.h"
#include "src/config/ConfigurationManager.h"
#include "WiFi.h"
#include "esp_sntp.h"
#include "esp_timer.h"
std::time_t wall = 1796946600;
std::time_t hostTime(std::time_t*) { return wall; }
std::tm* localtime_r(const time_t* timestamp, std::tm* result)
{ return localtime_s(result, timestamp) == 0 ? result : nullptr; }
int setenv(const char* key, const char* value, int){ return _putenv_s(key,value); }
#define tzset _tzset
#define time hostTime
#include "src/services/DateTimeService.cpp"
#undef time

DateTimeConfig desired;
uint32_t revision = 1, starts = 0, stops = 0, interval = 0;
uint64_t now = 0;
const char* server = nullptr;
void (*callback)(timeval*) = nullptr;
void (*entry)(void*) = nullptr;
void* task = nullptr;
DateTimeService* service = nullptr;
AppEvents::DateTimePayload latest{};
struct Done {};
bool simulated = false;
std::vector<std::string> statusTraces;
void captureSerial(const char* message)
{
    constexpr char prefix[] = "[DATETIME] NTP status: ";
    if (std::strncmp(message, prefix, sizeof(prefix) - 1) == 0)
        statusTraces.emplace_back(message + sizeof(prefix) - 1);
}

bool ConfigurationManager::copyDateTimeConfig(DateTimeConfig& config, uint32_t& previous) const
{
    if (previous == revision) return false;
    previous = revision;
    config = desired;
    return true;
}
PublishResult EventQueue::publish(const Event& event)
{
    assert(event.id() == AppEvents::DateTimeChanged && event.getPayload(latest));
    return PublishResult::Enqueued;
}
int xTaskCreatePinnedToCore(void(*run)(void*), const char*, unsigned, void* arg, unsigned, void** handle, int)
{
    entry=run;
    *handle=task=arg;
    return pdPASS;
}
void configTzTime(const char*,const char* name,const char*,const char*)
{
    assert(starts == stops);
    ++starts;
    server=name;
}
void esp_sntp_stop()
{
    assert(server && *server);
    ++stops;
}
void sntp_set_sync_interval(uint32_t ms){interval=ms;}
void sntp_set_time_sync_notification_cb(void(*fn)(timeval*)){assert(!callback);callback=fn;}
int64_t esp_timer_get_time(){return now*1000;}
void response(int64_t utc)
{
    wall=utc;
    timeval tv{utc};
    callback(&tv);
}
unsigned step=0;
void vTaskDelayUntil(TickType_t*, TickType_t)
{
    const auto sync=service->synchronization();
    if (simulated)
    {
        assert(std::strcmp(sync.status,"simulated")==0 && sync.count==0 && sync.intervalMs==0 &&
            !service->hasSynchronized() && latest.valid && !latest.synchronized);
        throw Done{};
    }
    switch (step++)
    {
        case 0:
            assert(!latest.valid && !starts && sync.count==0 && sync.intervalMs==0);
            assert(std::strcmp(sync.status,"waiting")==0);
            WiFi.connected=1;
            break;
        case 1:
            assert(starts==1 && stops==0 && interval==3600000);
            assert(service->synchronization().count==0);
            response(1796946600);
            response(1796946601);
            assert(service->hasSynchronized());
            break;
        case 2:
            assert(sync.count==2 && sync.ageMs==1000 && sync.lastUtc==1796946601);
            assert(latest.valid && latest.day==10 && latest.hour==23);
            std::strcpy(desired.timezone,"UTC-12");
            ++revision;
            break;
        case 3:
            assert(starts==1 && latest.utcTimestamp==1796946601 && latest.day==11 && latest.hour==11);
            wall-=300;
            WiFi.connected=0;
            std::strcpy(desired.ntpServers[0],"offline.example");
            desired.syncIntervalMs=30000;
            ++revision;
            std::strcpy(desired.ntpServers[0],"latest.example");
            desired.syncIntervalMs=15000;
            ++revision;
            break;
        case 4:
            assert(starts==1 && latest.utcTimestamp==wall && sync.ageMs==3000 && sync.intervalMs==3600000);
            wall+=600;
            WiFi.connected=1;
            break;
        case 5:
            assert(starts==2 && stops==1 && interval==15000 && std::strcmp(server,"latest.example")==0);
            assert(sync.count==2 && sync.ageMs==4000 && latest.utcTimestamp==wall);
            ++revision; // unrelated accepted configuration
            now=31000; // exactly twice the new interval after the response
            return;
        case 6:
            assert(starts==2 && sync.ageMs==30000 && std::strcmp(sync.status,"synchronized")==0);
            WiFi.connected=0;
            break;
        case 7:
            assert(starts==2 && sync.ageMs==31000 && std::strcmp(sync.status,"overdue")==0 && latest.valid);
            WiFi.connected=1;
            break;
        case 8:
            assert(starts==2 && stops==1 && latest.valid);
            response(wall-1200);
            break;
        case 9:
            assert(sync.count==3 && sync.ageMs==1000 && sync.lastUtc==wall && latest.utcTimestamp==wall &&
                std::strcmp(sync.status,"synchronized")==0);
            throw Done{};
    }
    now+=1000;
}
int main()
{
    EventQueue queue;
    ConfigurationManager configuration;
    DateTimeService ntp(queue,configuration);
    service=&ntp;
    std::strcpy(desired.timezone,"UTC0");
    assert(service->begin(desired));
    try {entry(task);} catch(const Done&) {}
    assert(step==10);
    DateTimeService simulation(queue,configuration);
    service=&simulation;
    simulated=true;
    DateTimeRuntimeConfig runtime;
    runtime.mode=DateTimeMode::Simulated;
    runtime.initialUtcTimestamp=1796946600;
    assert(service->begin(desired,runtime));
    try {entry(task);} catch(const Done&) {}
    assert((statusTraces == std::vector<std::string>{
        "waiting\r\n", "waiting -> synchronized\r\n", "synchronized -> overdue\r\n",
        "overdue -> synchronized\r\n", "simulated\r\n"
    }));
    std::puts("PASS DateTime task runtime, callback, age, rollover and reconnection scenarios");
}
