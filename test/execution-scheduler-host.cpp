#include "src/events/ExecutionScheduler.h"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace {
using Scheduler = ExecutionScheduler;
using EventSchedulerTypes::InvalidConsumer;
using EventSchedulerTypes::NoExecutionOperation;

static_assert(!std::is_copy_constructible<Scheduler>::value &&
              !std::is_copy_assignable<Scheduler>::value, "permit managers are non-copyable");

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

void unchanged(const Scheduler& scheduler, const Scheduler::Diagnostics& before) {
    const auto after = scheduler.diagnostics();
    CHECK(after.completedOperations == before.completedOperations);
    CHECK(after.maxWaitMs == before.maxWaitMs && after.averageWaitMs == before.averageWaitMs);
    CHECK(after.maxHoldMs == before.maxHoldMs && after.averageHoldMs == before.averageHoldMs);
    CHECK(after.activeConsumer == before.activeConsumer && after.activeOperation == before.activeOperation);
}

void initial() {
    Scheduler scheduler;
    CHECK(scheduler.available());
    const auto stats = scheduler.diagnostics();
    CHECK(stats.activeConsumer == InvalidConsumer && stats.activeOperation == NoExecutionOperation);
    CHECK(stats.completedOperations == 0);
    CHECK(stats.maxWaitMs == 0 && stats.averageWaitMs == 0);
    CHECK(stats.maxHoldMs == 0 && stats.averageHoldMs == 0);
    CHECK(!Scheduler::PermitToken{});
}

void grant() {
    Scheduler scheduler;
    const auto token = scheduler.grant(15, 255, 30, 42);
    CHECK(token && !scheduler.available());
    const auto active = scheduler.diagnostics();
    CHECK(active.activeConsumer == 15 && active.activeOperation == 255);
    CHECK(active.completedOperations == 0 && active.maxWaitMs == 12 && active.averageWaitMs == 12);
    CHECK(active.maxHoldMs == 0 && active.averageHoldMs == 0);
    CHECK(scheduler.release(token, 42));
}

void duplicateGrant() {
    Scheduler scheduler;
    const auto token = scheduler.grant(2, 3, 10, 20);
    CHECK(token);
    const auto active = scheduler.diagnostics();
    CHECK(!scheduler.grant(4, 5, 5, 30) && !scheduler.available());
    CHECK(!scheduler.grant(2, 3, 10, 31));
    unchanged(scheduler, active);
    CHECK(scheduler.release(token, 32));
}

void invalidGrant() {
    Scheduler scheduler;
    const auto before = scheduler.diagnostics();
    CHECK(!scheduler.grant(InvalidConsumer, 1, 1, 2));
    CHECK(!scheduler.grant(16, 1, 1, 2));
    CHECK(!scheduler.grant(254, 1, 1, 2));
    CHECK(!scheduler.grant(0, NoExecutionOperation, 1, 2));
    CHECK(scheduler.available());
    unchanged(scheduler, before);
    const auto valid = scheduler.grant(0, 1, 2, 3);
    CHECK(valid && scheduler.release(valid, 3));
}

void release() {
    Scheduler scheduler;
    const auto token = scheduler.grant(1, 2, 5, 8);
    CHECK(token && scheduler.release(token, 19) && scheduler.available());
    const auto stats = scheduler.diagnostics();
    CHECK(stats.activeConsumer == InvalidConsumer && stats.activeOperation == NoExecutionOperation);
    CHECK(stats.completedOperations == 1 && stats.maxHoldMs == 11 && stats.averageHoldMs == 11);
}

void invalidReleases() {
    Scheduler scheduler;
    CHECK(!scheduler.release({}, 1));
    const auto old = scheduler.grant(0, 1, 2, 3);
    CHECK(old && scheduler.release(old, 4));
    const auto idle = scheduler.diagnostics();
    CHECK(!scheduler.release(old, 5));
    unchanged(scheduler, idle);
    const auto current = scheduler.grant(0, 1, 5, 6);
    CHECK(current);
    const auto active = scheduler.diagnostics();
    CHECK(!scheduler.release(old, 7) && !scheduler.release({}, 7));
    CHECK(!scheduler.available());
    unchanged(scheduler, active);
    CHECK(scheduler.release(current, 8));
}

void sequential() {
    Scheduler scheduler;
    Scheduler::PermitToken previous;
    Scheduler::PermitToken first;
    for (uint32_t i = 0; i < 1024; ++i) {
        CHECK(scheduler.available());
        const auto now = i * 4;
        const auto current = scheduler.grant(0, 1, now, now + 1);
        CHECK(current && !scheduler.available());
        if (i == 0) {
            first = current;
        } else {
            CHECK(!scheduler.release(previous, now + 2));
            CHECK(!scheduler.release(first, now + 2));
        }
        CHECK(scheduler.release(current, now + 3));
        previous = current;
    }
    CHECK(scheduler.available() && scheduler.diagnostics().completedOperations == 1024);
}

void timing() {
    Scheduler scheduler;
    auto token = scheduler.grant(1, 1, 10, 10);
    CHECK(token && scheduler.release(token, 15));
    token = scheduler.grant(1, 2, 20, 29);
    CHECK(token && scheduler.release(token, 40));
    token = scheduler.grant(2, 2, 50, 70);
    CHECK(token);
    const auto active = scheduler.diagnostics();
    CHECK(active.completedOperations == 2 && active.maxWaitMs == 20 && active.averageWaitMs == 9);
    CHECK(active.maxHoldMs == 11 && active.averageHoldMs == 8);
    CHECK(scheduler.release(token, 73));
    const auto final = scheduler.diagnostics();
    CHECK(final.completedOperations == 3 && final.maxWaitMs == 20 && final.averageWaitMs == 9);
    CHECK(final.maxHoldMs == 11 && final.averageHoldMs == 6);
}

void timestampWrap() {
    constexpr auto last = std::numeric_limits<uint32_t>::max();
    Scheduler waitWrap;
    const auto waiting = waitWrap.grant(1, 1, last - 4, 3);
    CHECK(waiting && waitWrap.release(waiting, 7));
    CHECK(waitWrap.diagnostics().maxWaitMs == 8 && waitWrap.diagnostics().averageWaitMs == 8);
    CHECK(waitWrap.diagnostics().maxHoldMs == 4);

    Scheduler holdWrap;
    const auto holding = holdWrap.grant(1, 1, last - 10, last - 2);
    CHECK(holding && holdWrap.release(holding, 4));
    CHECK(holdWrap.diagnostics().maxWaitMs == 8);
    CHECK(holdWrap.diagnostics().maxHoldMs == 7 && holdWrap.diagnostics().averageHoldMs == 7);
}

void rejectionDiagnostics() {
    Scheduler scheduler;
    const auto old = scheduler.grant(1, 1, 4, 14);
    CHECK(old && scheduler.release(old, 26));
    const auto idle = scheduler.diagnostics();
    CHECK(!scheduler.grant(InvalidConsumer, 1, 0, 1000));
    CHECK(!scheduler.release(old, 1000));
    unchanged(scheduler, idle);
    const auto active = scheduler.grant(2, 2, 30, 40);
    CHECK(active);
    const auto before = scheduler.diagnostics();
    CHECK(!scheduler.grant(3, 3, 0, 5000));
    CHECK(!scheduler.release(old, 6000) && !scheduler.release({}, 7000));
    unchanged(scheduler, before);
    CHECK(scheduler.release(active, 52));
    CHECK(scheduler.diagnostics().maxHoldMs == 12 && scheduler.diagnostics().averageHoldMs == 12);
}

void independent() {
    Scheduler first;
    Scheduler second;
    const auto a = first.grant(1, 2, 0, 3);
    CHECK(a && !first.available() && second.available());
    const auto b = second.grant(3, 4, 10, 20);
    CHECK(b && !second.available());
    CHECK(first.diagnostics().activeConsumer == 1 && first.diagnostics().activeOperation == 2);
    const auto before = second.diagnostics();
    CHECK(first.release(a, 9));
    CHECK(first.available() && !second.available());
    unchanged(second, before);
    CHECK(second.release(b, 31));
    CHECK(first.diagnostics().averageHoldMs == 6 && second.diagnostics().averageHoldMs == 11);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(); } tests[] = {
        {"EX-01", initial}, {"EX-02", grant}, {"EX-03", duplicateGrant}, {"EX-04", invalidGrant},
        {"EX-05", release}, {"EX-06", invalidReleases}, {"EX-07", sequential}, {"EX-08", timing},
        {"EX-09", timestampWrap}, {"EX-10", rejectionDiagnostics}, {"EX-11", independent}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            test.run();
            std::cout << test.id << " PASS\n";
        } catch (const std::exception& error) {
            failed = true;
            std::cout << test.id << " FAIL " << error.what() << '\n';
        }
    }
    return failed ? 1 : 0;
}
