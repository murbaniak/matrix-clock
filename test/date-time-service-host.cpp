#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>
#include "src/app/AppTopics.h"
#include "src/core/FixedPoolBackend.h"
#include "src/events/DeliveryContexts.h"
#include "src/events/EventScheduler.h"
#include "src/services/DateTimeData.h"
#include "src/services/DateTimeService.h"
#include "src/config/ConfigurationManager.h"
#include "src/config/ConfigurationStorage.h"
#include "src/config/CredentialStorage.h"
#include "src/core/FlashWriteCoordinator.h"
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
void* taskArgument = nullptr;
tskTaskControlBlock producerTask, displayTask;
DateTimeService* service = nullptr;
struct DateTimeConsumer : SchedulerEventListener
{
    DateTimeData latest{};
    unsigned deliveries = 0;

    void onNotification(const NotificationContext& notification) override
    {
        assert(xTaskGetCurrentTaskHandle() == &displayTask);
        assert(notification.topic() == AppTopics::DateTimeChanged);
        const auto* data = notification.get<DateTimeData>();
        assert(data);
        latest = *data;
        ++deliveries;
    }
};
DateTimeConsumer timeConsumer, dateConsumer;
const DateTimeData& latest = timeConsumer.latest;
FixedPoolBackend backend;
PayloadManager payloads(backend);
EventScheduler scheduler(payloads);
EventScheduler::ConsumerId displayConsumer = EventSchedulerTypes::InvalidConsumer;
struct Done {};
bool simulated = false;
std::vector<std::string> statusTraces;
std::vector<std::string> publicationFailures;
void captureSerial(const char* message)
{
    constexpr char prefix[] = "[DATETIME] NTP status: ";
    if (std::strncmp(message, prefix, sizeof(prefix) - 1) == 0)
        statusTraces.emplace_back(message + sizeof(prefix) - 1);
    constexpr char failurePrefix[] = "[DATETIME] Event publication failed: ";
    if (std::strncmp(message, failurePrefix, sizeof(failurePrefix) - 1) == 0)
        publicationFailures.emplace_back(message + sizeof(failurePrefix) - 1);
}

// The fixture supplies configuration snapshots directly and performs no storage writes.
FlashWriteCoordinator::FlashWriteCoordinator()
    : _writerMutex(nullptr), _stateChanged(nullptr)
{
}

ConfigurationStorage::ConfigurationStorage(FlashWriteCoordinator& coordinator)
    : _flashWriteCoordinator(coordinator)
{
}

CredentialStorage::CredentialStorage(FlashWriteCoordinator& coordinator)
    : _flashWriteCoordinator(coordinator)
{
}

ConfigurationManager::ConfigurationManager(ConfigurationStorage& storage, CredentialStorage& credentials)
    : _configurationStorage(&storage), _credentialStorage(&credentials)
{
}

bool ConfigurationManager::copyDateTimeConfig(DateTimeConfig& config, uint32_t& previous) const
{
    if (previous == revision) return false;
    previous = revision;
    config = desired;
    return true;
}
void assertPayloadsReclaimed()
{
    const auto diagnostics = payloads.diagnostics();
    assert(diagnostics.inUse == 0 && diagnostics.backendStorage.inUse == 0);
    assert(backend.statistics().allocatedBytes == 0);
}

void dispatchSnapshot()
{
    assert(xTaskGetCurrentTaskHandle() == &producerTask);
    const auto before = timeConsumer.deliveries;
    HostFreeRTOS::currentTask = &displayTask;
    assert(ulTaskNotifyTake(pdTRUE, 0) > 0);
    scheduler.dispatchPending(displayConsumer);
    HostFreeRTOS::currentTask = &producerTask;
    assert(timeConsumer.deliveries == before + 1 && dateConsumer.deliveries == before + 1);
    const auto fields = [](const DateTimeData& data) {
        return std::tie(data.utcTimestamp, data.monotonicMs, data.year, data.month, data.day,
                        data.hour, data.minute, data.second, data.dayOfWeek, data.valid, data.synchronized);
    };
    assert(fields(latest) == fields(dateConsumer.latest));
    assert(latest.monotonicMs == now);
    assertPayloadsReclaimed();
}

int xTaskCreatePinnedToCore(void(*run)(void*), const char*, unsigned, void* arg, unsigned, TaskHandle_t* handle, int)
{
    entry=run;
    taskArgument=arg;
    *handle=&producerTask;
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
unsigned simulatedStep = 0;
uint64_t simulatedStartMs = 0;
constexpr int64_t SimulatedStartUtc = 1796946600;
std::vector<void*> occupiedBlocks;
void vTaskDelayUntil(TickType_t*, TickType_t intervalTicks)
{
    assert(intervalTicks == 1000 && xTaskGetCurrentTaskHandle() == &producerTask);
    if (!scheduler.registrationFrozen())
    {
        assert(backend.statistics().allocationAttempts == 0);
        assert(timeConsumer.deliveries == 0 && dateConsumer.deliveries == 0);
        assert(displayTask.count == 0 && publicationFailures.empty());
        assertPayloadsReclaimed();
        assert(scheduler.freezeRegistration());
        std::puts("PASS DateTime scheduler suppresses publication before registration freeze");
        return;
    }

    const auto sync=service->synchronization();
    if (simulated)
    {
        switch (simulatedStep++)
        {
            case 0:
                dispatchSnapshot();
                assert(std::strcmp(sync.status,"simulated")==0 && sync.count==0 && sync.intervalMs==0 &&
                    !service->hasSynchronized() && latest.valid && !latest.synchronized);
                assert(latest.utcTimestamp == SimulatedStartUtc);
                break;
            case 1:
                // Leave this snapshot pending so the next iteration replaces it.
                assert(payloads.diagnostics().inUse == 1);
                break;
            case 2:
                assert(payloads.diagnostics().inUse == 1 && publicationFailures.empty());
                dispatchSnapshot();
                assert(latest.utcTimestamp == SimulatedStartUtc + 2);
                std::puts("PASS DateTime scheduler replaces an undelivered snapshot");
                while (auto* block = backend.allocate(sizeof(DateTimeData), alignof(DateTimeData),
                                                      PayloadCapacity::Ordinary))
                    occupiedBlocks.push_back(block);
                assert(!occupiedBlocks.empty());
                break;
            case 3:
                assert(publicationFailures.size() == 1);
                assert(publicationFailures.front() == std::to_string(static_cast<unsigned>(
                    EventScheduler::AdmissionResult::PayloadCapacityExhausted)) + "\r\n");
                assert(displayTask.count == 0 && payloads.diagnostics().inUse == 0);
                assert(latest.monotonicMs == simulatedStartMs + 2000);
                for (auto* block : occupiedBlocks)
                    backend.deallocate(block, sizeof(DateTimeData), alignof(DateTimeData), PayloadCapacity::Ordinary);
                occupiedBlocks.clear();
                assertPayloadsReclaimed();
                break;
            case 4:
                dispatchSnapshot();
                assert(latest.utcTimestamp == SimulatedStartUtc + 4);
                assert(publicationFailures.size() == 1);
                std::puts("PASS DateTime scheduler recovers on the next tick with a fresh snapshot and reclaims payloads");
                throw Done{};
        }
        now += 1000;
        return;
    }
    dispatchSnapshot();
    switch (step++)
    {
        case 0:
            assert(!latest.valid && !starts && sync.count==0 && sync.intervalMs==0);
            assert(std::strcmp(sync.status,"waiting")==0);
            assert(latest.utcTimestamp == wall && timeConsumer.deliveries == 1);
            std::puts("PASS DateTime scheduler delivers the initial post-freeze snapshot to both typed consumers");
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
    assert(scheduler.registerNotificationPolicy(AppTopics::DateTimeChanged, AppTopics::DateTimeChangedPolicy));
    displayConsumer = scheduler.registerConsumer(timeConsumer, &displayTask);
    const auto dateConsumerId = scheduler.registerConsumer(dateConsumer, &displayTask);
    assert(displayConsumer != EventSchedulerTypes::InvalidConsumer);
    assert(dateConsumerId != EventSchedulerTypes::InvalidConsumer && dateConsumerId != displayConsumer);
    assert(scheduler.subscribeNotification(displayConsumer, AppTopics::DateTimeChanged));
    assert(scheduler.subscribeNotification(dateConsumerId, AppTopics::DateTimeChanged));
    FlashWriteCoordinator flashWriteCoordinator;
    ConfigurationStorage configurationStorage(flashWriteCoordinator);
    CredentialStorage credentialStorage(flashWriteCoordinator);
    ConfigurationManager configuration(configurationStorage, credentialStorage);
    DateTimeService ntp(scheduler,configuration);
    service=&ntp;
    std::strcpy(desired.timezone,"UTC0");
    assert(service->begin(desired));
    HostFreeRTOS::currentTask = &producerTask;
    try {entry(taskArgument);} catch(const Done&) {}
    assert(step==10);
    DateTimeService simulation(scheduler,configuration);
    service=&simulation;
    simulated=true;
    DateTimeRuntimeConfig runtime;
    runtime.mode=DateTimeMode::Simulated;
    runtime.initialUtcTimestamp=SimulatedStartUtc;
    simulatedStartMs = now;
    assert(service->begin(desired,runtime));
    try {entry(taskArgument);} catch(const Done&) {}
    assert(simulatedStep == 5);
    assert((statusTraces == std::vector<std::string>{
        "waiting\r\n", "waiting -> synchronized\r\n", "synchronized -> overdue\r\n",
        "overdue -> synchronized\r\n", "simulated\r\n"
    }));
    std::puts("PASS DateTime task runtime, callback, age, rollover and reconnection scenarios");
}
