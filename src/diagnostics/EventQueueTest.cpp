#include "EventQueueTest.h"

#include <Arduino.h>

#include "../events/EventQueue.h"

namespace
{
    constexpr EventId FifoEventId = 1000;
    constexpr EventId ReplaceEventId = 1001;

    constexpr EventPolicy FifoPolicy
    {
        QueuePolicy::FIFO,
        RetentionPolicy::None
    };

    constexpr EventPolicy ReplacePolicy
    {
        QueuePolicy::ReplacePending,
        RetentionPolicy::RetainLatest
    };

    Event createFifoEvent(int32_t value)
    {
        return Event::create(
            FifoEventId,
            FifoPolicy,
            value
        );
    }

    Event createReplaceEvent(int32_t value)
    {
        return Event::create(
            ReplaceEventId,
            ReplacePolicy,
            value
        );
    }

    bool receiveExpected(
        EventQueue& queue,
        EventId expectedId,
        int32_t expectedValue)
    {
        Event event;
        int32_t value = 0;

        return
            queue.receive(event, 0) &&
            event.id() == expectedId &&
            event.getPayload(value) &&
            value == expectedValue;
    }

    void drain(EventQueue& queue)
    {
        Event event;

        while (queue.receive(event, 0))
        {
        }
    }

    bool testEmptyQueue(EventQueue& queue)
    {
        Event event;

        return
            queue.empty() &&
            queue.size() == 0 &&
            !queue.receive(event, 0);
    }

    bool testInvalidEvent(EventQueue& queue)
    {
        Event event;

        return
            queue.publish(event) ==
                PublishResult::InvalidEvent &&
            queue.empty();
    }

    bool testFifo(EventQueue& queue)
    {
        return
            queue.publish(createFifoEvent(10)) ==
                PublishResult::Enqueued &&

            queue.publish(createFifoEvent(20)) ==
                PublishResult::Enqueued &&

            queue.publish(createFifoEvent(30)) ==
                PublishResult::Enqueued &&

            queue.size() == 3 &&

            receiveExpected(queue, FifoEventId, 10) &&
            receiveExpected(queue, FifoEventId, 20) &&
            receiveExpected(queue, FifoEventId, 30) &&

            testEmptyQueue(queue);
    }

    bool testReplacement(EventQueue& queue)
    {
        return
            queue.publish(createReplaceEvent(10)) ==
                PublishResult::Enqueued &&

            queue.publish(createReplaceEvent(20)) ==
                PublishResult::Replaced &&

            queue.publish(createReplaceEvent(30)) ==
                PublishResult::Replaced &&

            queue.size() == 1 &&

            receiveExpected(queue, ReplaceEventId, 30) &&

            testEmptyQueue(queue);
    }

    bool testMixedPolicies(EventQueue& queue)
    {
        return
            queue.publish(createFifoEvent(10)) ==
                PublishResult::Enqueued &&

            queue.publish(createReplaceEvent(20)) ==
                PublishResult::Enqueued &&

            queue.publish(createFifoEvent(30)) ==
                PublishResult::Enqueued &&

            queue.publish(createReplaceEvent(40)) ==
                PublishResult::Replaced &&

            queue.size() == 3 &&

            receiveExpected(queue, FifoEventId, 10) &&
            receiveExpected(queue, ReplaceEventId, 40) &&
            receiveExpected(queue, FifoEventId, 30) &&

            testEmptyQueue(queue);
    }

    bool testOverflow(EventQueue& queue)
    {
        for (size_t i = 0; i < queue.capacity(); ++i)
        {
            if (queue.publish(createFifoEvent(i)) !=
                PublishResult::Enqueued)
            {
                return false;
            }
        }

        if (queue.size() != queue.capacity())
        {
            return false;
        }

        if (queue.publish(createFifoEvent(999)) !=
            PublishResult::QueueFull)
        {
            return false;
        }

        // A new ReplacePending event must also be
        // rejected if no matching event exists.

        if (queue.publish(createReplaceEvent(999)) !=
            PublishResult::QueueFull)
        {
            return false;
        }

        for (size_t i = 0; i < queue.capacity(); ++i)
        {
            if (!receiveExpected(queue, FifoEventId, i))
            {
                return false;
            }
        }

        return testEmptyQueue(queue);
    }

    bool testReplacementWhenFull(EventQueue& queue)
    {
        if (queue.publish(createReplaceEvent(100)) !=
            PublishResult::Enqueued)
        {
            return false;
        }

        for (size_t i = 1; i < queue.capacity(); ++i)
        {
            if (queue.publish(createFifoEvent(i)) !=
                PublishResult::Enqueued)
            {
                return false;
            }
        }

        if (queue.publish(createReplaceEvent(200)) !=
            PublishResult::Replaced)
        {
            return false;
        }

        if (queue.size() != queue.capacity())
        {
            return false;
        }

        if (!receiveExpected(queue, ReplaceEventId, 200))
        {
            return false;
        }

        for (size_t i = 1; i < queue.capacity(); ++i)
        {
            if (!receiveExpected(queue, FifoEventId, i))
            {
                return false;
            }
        }

        return testEmptyQueue(queue);
    }

    bool testWraparound(EventQueue& queue)
    {
        const size_t capacity = queue.capacity();
        const size_t half = capacity / 2;

        // Fill the queue.

        for (size_t i = 0; i < capacity; ++i)
        {
            if (queue.publish(createFifoEvent(i)) !=
                PublishResult::Enqueued)
            {
                return false;
            }
        }

        // Consume the first half.

        for (size_t i = 0; i < half; ++i)
        {
            if (!receiveExpected(queue, FifoEventId, i))
            {
                return false;
            }
        }

        // Refill, forcing circular buffer wraparound.

        for (size_t i = capacity;
             i < capacity + half;
             ++i)
        {
            if (queue.publish(createFifoEvent(i)) !=
                PublishResult::Enqueued)
            {
                return false;
            }
        }

        if (queue.size() != capacity)
        {
            return false;
        }

        // Verify ordering across the boundary.

        for (size_t i = half;
             i < capacity + half;
             ++i)
        {
            if (!receiveExpected(queue, FifoEventId, i))
            {
                return false;
            }
        }

        return testEmptyQueue(queue);
    }

    struct TestCase
    {
        const char* name;
        bool (*execute)(EventQueue&);
    };

    constexpr TestCase Tests[] =
    {
        { "Empty queue", testEmptyQueue },
        { "Invalid event", testInvalidEvent },
        { "FIFO ordering", testFifo },
        { "Replace pending", testReplacement },
        { "Mixed policies", testMixedPolicies },
        { "Queue overflow", testOverflow },
        { "Replace when full", testReplacementWhenFull },
        { "Circular wraparound", testWraparound }
    };
}

bool EventQueueTest::run()
{
    Serial.println("[EVENT TEST] Starting...");

    static EventQueue queue;

    if (!queue.begin())
    {
        Serial.println(
            "[EVENT TEST] Queue initialization failed"
        );

        return false;
    }

    drain(queue);

    Serial.printf(
        "[EVENT TEST] Event size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(Event))
    );

    Serial.printf(
        "[EVENT TEST] Queue size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(EventQueue))
    );

    bool allPassed = true;

    for (const TestCase& test : Tests)
    {
        const bool passed = test.execute(queue);

        Serial.printf(
            "[EVENT TEST] %-22s %s\r\n",
            test.name,
            passed ? "PASS" : "FAIL"
        );

        allPassed = allPassed && passed;

        drain(queue);
    }

    Serial.printf(
        "[EVENT TEST] Result: %s\r\n",
        allPassed ? "PASS" : "FAIL"
    );

    return allPassed;
}