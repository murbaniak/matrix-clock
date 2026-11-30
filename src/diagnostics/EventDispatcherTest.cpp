#include "EventDispatcherTest.h"

#include <Arduino.h>

#include "../events/EventQueue.h"
#include "../events/EventDispatcher.h"
#include "../events/EventListener.h"

namespace
{
    constexpr EventId StateEventId = 1100;
    constexpr EventId TransientEventId = 1101;

    constexpr EventPolicy StatePolicy
    {
        QueuePolicy::ReplacePending,
        RetentionPolicy::RetainLatest
    };

    constexpr EventPolicy TransientPolicy
    {
        QueuePolicy::FIFO,
        RetentionPolicy::None
    };

    Event createStateEvent(int32_t value)
    {
        return Event::create(
            StateEventId,
            StatePolicy,
            value
        );
    }

    Event createTransientEvent(int32_t value)
    {
        return Event::create(
            TransientEventId,
            TransientPolicy,
            value
        );
    }

    // ----------------------------------------------
    // Test listener
    // ----------------------------------------------

    class TestListener : public EventListener
    {
    public:
        size_t receivedCount = 0;

        EventId lastEventId = 0;

        int32_t lastValue = 0;

        bool payloadValid = false;

        void onEvent(const Event& event) override
        {
            ++receivedCount;

            lastEventId = event.id();

            payloadValid = event.getPayload(lastValue);
        }

        bool received(
            size_t count,
            EventId id,
            int32_t value) const
        {
            return
                receivedCount == count &&
                lastEventId == id &&
                lastValue == value &&
                payloadValid;
        }
    };

    class ReentrantListener : public EventListener
    {
    public:
        explicit ReentrantListener(
            EventDispatcher& dispatcher)
            : _dispatcher(dispatcher)
        {
        }

        size_t receivedCount = 0;

        bool recursiveDispatchSucceeded = false;

        void onEvent(const Event& event) override
        {
            ++receivedCount;

            recursiveDispatchSucceeded =
                _dispatcher.dispatchNext(0);
        }

    private:
        EventDispatcher& _dispatcher;
    };

    // ----------------------------------------------
    // Single listener
    // ----------------------------------------------

    bool testSingleListener(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, listener) &&

            queue.publish(createStateEvent(10)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            listener.received(1, StateEventId, 10) &&

            queue.empty();
    }

    // ----------------------------------------------
    // Multiple listeners
    // ----------------------------------------------

    bool testMultipleListeners(EventQueue& queue)
    {
        TestListener first;
        TestListener second;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, first) &&

            dispatcher.subscribe(
                StateEventId, second) &&

            queue.publish(createStateEvent(20)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            first.received(1, StateEventId, 20) &&
            second.received(1, StateEventId, 20);
    }

    // ----------------------------------------------
    // Multiple event types
    // ----------------------------------------------

    bool testMultipleEventTypes(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, listener) &&

            dispatcher.subscribe(
                TransientEventId, listener) &&

            queue.publish(createStateEvent(10)) ==
                PublishResult::Enqueued &&

            queue.publish(createTransientEvent(20)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            listener.received(1, StateEventId, 10) &&

            dispatcher.dispatchNext() &&

            listener.received(2, TransientEventId, 20);
    }

    // ----------------------------------------------
    // Event filtering
    // ----------------------------------------------

    bool testEventFiltering(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, listener) &&

            queue.publish(createTransientEvent(10)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            listener.receivedCount == 0;
    }

    // ----------------------------------------------
    // Duplicate subscription
    // ----------------------------------------------

    bool testDuplicateSubscription(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, listener) &&

            dispatcher.subscribe(
                StateEventId, listener) &&

            dispatcher.subscriptionCount() == 1 &&

            queue.publish(createStateEvent(30)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            listener.received(1, StateEventId, 30);
    }

    // ----------------------------------------------
    // Retain latest event
    // ----------------------------------------------

    bool testRetention(EventQueue& queue)
    {
        EventDispatcher dispatcher(queue);

        Event retained;
        int32_t value = 0;

        return
            queue.publish(createStateEvent(10)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            queue.publish(createStateEvent(20)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            dispatcher.retainedEventCount() == 1 &&

            dispatcher.getRetainedEvent(
                StateEventId, retained) &&

            retained.getPayload(value) &&

            value == 20 &&

            queue.empty();
    }

    // ----------------------------------------------
    // Late subscription
    // ----------------------------------------------

    bool testLateSubscription(EventQueue& queue)
    {
        TestListener first;
        TestListener second;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, first) &&

            queue.publish(createStateEvent(40)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            first.received(1, StateEventId, 40) &&

            dispatcher.subscribe(
                StateEventId, second) &&

            second.received(1, StateEventId, 40) &&

            first.receivedCount == 1 &&

            queue.empty();
    }

    // ----------------------------------------------
    // Retention without listeners
    // ----------------------------------------------

    bool testRetentionWithoutListeners(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscriptionCount() == 0 &&

            queue.publish(createStateEvent(50)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            dispatcher.retainedEventCount() == 1 &&

            dispatcher.subscribe(
                StateEventId, listener) &&

            listener.received(1, StateEventId, 50);
    }

    // ----------------------------------------------
    // Transient events
    // ----------------------------------------------

    bool testTransientEvents(EventQueue& queue)
    {
        TestListener first;
        TestListener second;

        EventDispatcher dispatcher(queue);

        Event retained;

        return
            dispatcher.subscribe(
                TransientEventId, first) &&

            queue.publish(createTransientEvent(60)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            first.received(1, TransientEventId, 60) &&

            dispatcher.retainedEventCount() == 0 &&

            !dispatcher.getRetainedEvent(
                TransientEventId, retained) &&

            dispatcher.subscribe(
                TransientEventId, second) &&

            second.receivedCount == 0;
    }

    // ----------------------------------------------
    // Unsubscribe
    // ----------------------------------------------

    bool testUnsubscribe(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, listener) &&

            dispatcher.subscribe(
                TransientEventId, listener) &&

            dispatcher.unsubscribe(
                StateEventId, listener) &&

            dispatcher.subscriptionCount() == 1 &&

            queue.publish(createStateEvent(70)) ==
                PublishResult::Enqueued &&

            queue.publish(createTransientEvent(80)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchPending() == 2 &&

            listener.received(1, TransientEventId, 80);
    }

    // ----------------------------------------------
    // Unsubscribe all
    // ----------------------------------------------

    bool testUnsubscribeAll(EventQueue& queue)
    {
        TestListener first;
        TestListener second;

        EventDispatcher dispatcher(queue);

        return
            dispatcher.subscribe(
                StateEventId, first) &&

            dispatcher.subscribe(
                TransientEventId, first) &&

            dispatcher.subscribe(
                StateEventId, second) &&

            dispatcher.unsubscribeAll(first) == 2 &&

            dispatcher.subscriptionCount() == 1 &&

            queue.publish(createStateEvent(90)) ==
                PublishResult::Enqueued &&

            queue.publish(createTransientEvent(100)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchPending() == 2 &&

            first.receivedCount == 0 &&

            second.received(1, StateEventId, 90);
    }

    // ----------------------------------------------
    // Bounded dispatch
    // ----------------------------------------------

    bool testBoundedDispatch(EventQueue& queue)
    {
        TestListener listener;

        EventDispatcher dispatcher(queue);

        if (!dispatcher.subscribe(
                TransientEventId, listener))
        {
            return false;
        }

        for (int32_t i = 1; i <= 5; ++i)
        {
            if (queue.publish(createTransientEvent(i)) !=
                PublishResult::Enqueued)
            {
                return false;
            }
        }

        return
            dispatcher.dispatchPending(0) == 0 &&

            queue.size() == 5 &&

            dispatcher.dispatchPending(2) == 2 &&

            listener.received(2, TransientEventId, 2) &&

            queue.size() == 3 &&

            dispatcher.dispatchPending() == 3 &&

            listener.received(5, TransientEventId, 5) &&

            queue.empty();
    }

    // ----------------------------------------------
    // Reentrant dispatch protection
    // ----------------------------------------------

    bool testReentrantDispatch(EventQueue& queue)
    {
        EventDispatcher dispatcher(queue);

        ReentrantListener listener(dispatcher);

        return
            dispatcher.subscribe(
                TransientEventId, listener) &&

            queue.publish(createTransientEvent(1)) ==
                PublishResult::Enqueued &&

            queue.publish(createTransientEvent(2)) ==
                PublishResult::Enqueued &&

            dispatcher.dispatchNext() &&

            listener.receivedCount == 1 &&

            !listener.recursiveDispatchSucceeded &&

            queue.size() == 1 &&

            dispatcher.dispatchNext() &&

            listener.receivedCount == 2 &&

            !listener.recursiveDispatchSucceeded &&

            queue.empty();
    }

    // ----------------------------------------------
    // Test registry
    // ----------------------------------------------

    struct TestCase
    {
        const char* name;
        bool (*execute)(EventQueue&);
    };

    constexpr TestCase Tests[] =
    {
        { "Single listener", testSingleListener },
        { "Multiple listeners", testMultipleListeners },
        { "Multiple event types", testMultipleEventTypes },
        { "Event filtering", testEventFiltering },
        { "Duplicate subscription", testDuplicateSubscription },
        { "Retain latest", testRetention },
        { "Late subscription", testLateSubscription },
        { "Retention without listeners", testRetentionWithoutListeners },
        { "Transient events", testTransientEvents },
        { "Unsubscribe", testUnsubscribe },
        { "Unsubscribe all", testUnsubscribeAll },
        { "Bounded dispatch", testBoundedDispatch },
        { "Reentrant dispatch", testReentrantDispatch }
    };

    void drain(EventQueue& queue)
    {
        Event event;

        while (queue.receive(event, 0))
        {
        }
    }
}

// --------------------------------------------------
// Run all tests
// --------------------------------------------------

bool EventDispatcherTest::run()
{
    Serial.println("[DISPATCH TEST] Starting...");

    static EventQueue queue;

    if (!queue.begin())
    {
        Serial.println(
            "[DISPATCH TEST] Queue initialization failed"
        );

        return false;
    }

    drain(queue);

    Serial.printf(
        "[DISPATCH TEST] Dispatcher size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(EventDispatcher))
    );

    bool allPassed = true;

    for (const TestCase& test : Tests)
    {
        const bool passed = test.execute(queue);

        Serial.printf(
            "[DISPATCH TEST] %-28s %s\r\n",
            test.name,
            passed ? "PASS" : "FAIL"
        );

        allPassed = allPassed && passed;

        drain(queue);
    }

    Serial.printf(
        "[DISPATCH TEST] Result: %s\r\n",
        allPassed ? "PASS" : "FAIL"
    );

    return allPassed;
}