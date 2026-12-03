#include "DiagnosticsConfig.h"

#if DIAGNOSTICS_LEVEL >= 1

#include "DisplaySequenceTest.h"

#include <Arduino.h>

#include "../display/DisplaySequence.h"

namespace
{
    class TestView : public View
    {
    public:
        const char* name() const override
        {
            return "TestView";
        }

        void render(
            Graphics& /* graphics */,
            uint64_t /* nowMs */) override
        {
        }
    };

    bool report(const char* name, bool passed)
    {
        if (!passed)
        {
            Serial.printf(
                "[SEQUENCE TEST] %-30s %s\r\n",
                name,
                passed ? "PASS" : "FAIL"
            );
        }

        return passed;
    }

    bool testEmptySequence()
    {
        ViewRegistry registry;
        DisplaySequence sequence(registry);

        return sequence.count() == 0 &&
               sequence.enabledCount() == 0 &&
               sequence.totalDurationMs() == 0 &&
               sequence.getEntry(0) == nullptr &&
               !sequence.isValid();
    }

    bool testSingleEntry()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        if (!sequence.addEntry("time", 10000))
        {
            return false;
        }

        const auto* entry = sequence.getEntry(0);

        return entry != nullptr &&
               entry->view == &view &&
               entry->enabled &&
               entry->durationMs == 10000 &&
               sequence.count() == 1 &&
               sequence.enabledCount() == 1 &&
               sequence.totalDurationMs() == 10000 &&
               sequence.isValid();
    }

    bool testSequenceOrder()
    {
        ViewRegistry registry;

        TestView time;
        TestView date;
        TestView indoor;

        registry.registerView("time", time);
        registry.registerView("date", date);
        registry.registerView("indoor", indoor);

        DisplaySequence sequence(registry);

        if (!sequence.addEntry("date", 4000) ||
            !sequence.addEntry("indoor", 5000) ||
            !sequence.addEntry("time", 10000))
        {
            return false;
        }

        return sequence.count() == 3 &&
               sequence.getEntry(0)->view == &date &&
               sequence.getEntry(1)->view == &indoor &&
               sequence.getEntry(2)->view == &time &&
               sequence.totalDurationMs() == 19000;
    }

    bool testRepeatedView()
    {
        ViewRegistry registry;

        TestView time;
        TestView date;

        registry.registerView("time", time);
        registry.registerView("date", date);

        DisplaySequence sequence(registry);

        if (!sequence.addEntry("time", 10000) ||
            !sequence.addEntry("date", 4000) ||
            !sequence.addEntry("time", 5000))
        {
            return false;
        }

        return sequence.count() == 3 &&
               sequence.getEntry(0)->view == &time &&
               sequence.getEntry(2)->view == &time &&
               sequence.getEntry(0)->durationMs == 10000 &&
               sequence.getEntry(2)->durationMs == 5000 &&
               sequence.totalDurationMs() == 19000;
    }

    bool testDisabledEntry()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        if (!sequence.addEntry("time", 10000, true) ||
            !sequence.addEntry("time", 5000, false))
        {
            return false;
        }

        return sequence.count() == 2 &&
               sequence.enabledCount() == 1 &&
               sequence.totalDurationMs() == 10000 &&
               sequence.getEntry(0)->enabled &&
               !sequence.getEntry(1)->enabled &&
               sequence.isValid();
    }

    bool testAllDisabled()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        return sequence.addEntry("time", 10000, false) &&
               sequence.count() == 1 &&
               sequence.enabledCount() == 0 &&
               sequence.totalDurationMs() == 0 &&
               !sequence.isValid();
    }

    bool testNextEnabledEntry()
    {
        ViewRegistry registry;
        TestView view;
        registry.registerView("time", view);
        DisplaySequence sequence(registry);
        size_t index = 0;

        return !sequence.findNextEnabledEntry(0, index) &&
               sequence.addEntry("time", 1000, false) &&
               !sequence.findNextEnabledEntry(0, index) &&
               sequence.addEntry("time", 2000) &&
               sequence.addEntry("time", 3000, false) &&
               sequence.addEntry("time", 4000) &&
               sequence.findNextEnabledEntry(2, index) && index == 3 &&
               sequence.getEntry(index)->durationMs == 4000 &&
               sequence.findNextEnabledEntry(4, index) && index == 1 &&
               sequence.getEntry(index)->durationMs == 2000;
    }

    bool testUnknownView()
    {
        ViewRegistry registry;
        DisplaySequence sequence(registry);

        return !sequence.addEntry("unknown", 1000) &&
               !sequence.addEntry(nullptr, 1000) &&
               !sequence.addEntry("", 1000) &&
               sequence.count() == 0;
    }

    bool testInvalidDuration()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        return !sequence.addEntry("time", 0) &&
               !sequence.addEntry("time", 0, false) &&
               sequence.count() == 0;
    }

    bool testInvalidIndex()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        return sequence.addEntry("time", 10000) &&
               sequence.getEntry(0) != nullptr &&
               sequence.getEntry(1) == nullptr &&
               sequence.getEntry(100) == nullptr;
    }

    bool testCapacity()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        for (size_t i = 0;
             i < DisplaySequence::MaxEntries;
             ++i)
        {
            if (!sequence.addEntry("time", 1000))
            {
                return false;
            }
        }

        return sequence.count() ==
                   DisplaySequence::MaxEntries &&
               !sequence.addEntry("time", 1000) &&
               sequence.count() ==
                   DisplaySequence::MaxEntries &&
               sequence.totalDurationMs() == 32000;
    }

    bool testDurationOverflow()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        return sequence.addEntry("time", UINT32_MAX) &&
               sequence.addEntry("time", UINT32_MAX) &&
               sequence.totalDurationMs() ==
                   2ULL * UINT32_MAX;
    }

    bool testClear()
    {
        ViewRegistry registry;
        TestView view;

        registry.registerView("time", view);

        DisplaySequence sequence(registry);

        if (!sequence.addEntry("time", 10000))
        {
            return false;
        }

        sequence.clear();

        if (sequence.count() != 0 ||
            sequence.enabledCount() != 0 ||
            sequence.totalDurationMs() != 0 ||
            sequence.isValid() ||
            sequence.getEntry(0) != nullptr)
        {
            return false;
        }

        return sequence.addEntry("time", 5000) &&
               sequence.count() == 1 &&
               sequence.totalDurationMs() == 5000 &&
               sequence.isValid();
    }
}

bool DisplaySequenceTest::run()
{
    Serial.println();
    bool passed = true;

    passed &= report(
        "Empty sequence",
        testEmptySequence());

    passed &= report(
        "Single entry",
        testSingleEntry());

    passed &= report(
        "Sequence order",
        testSequenceOrder());

    passed &= report(
        "Repeated view",
        testRepeatedView());

    passed &= report(
        "Disabled entry",
        testDisabledEntry());

    passed &= report(
        "All entries disabled",
        testAllDisabled());

    passed &= report(
        "Next enabled entry and wrap",
        testNextEnabledEntry());

    passed &= report(
        "Unknown view",
        testUnknownView());

    passed &= report(
        "Invalid duration",
        testInvalidDuration());

    passed &= report(
        "Invalid index",
        testInvalidIndex());

    passed &= report(
        "Sequence capacity",
        testCapacity());

    passed &= report(
        "Duration overflow",
        testDurationOverflow());

    passed &= report(
        "Clear and reuse",
        testClear());

    return passed;
}

#endif
