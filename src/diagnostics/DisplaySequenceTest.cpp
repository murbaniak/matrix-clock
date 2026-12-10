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
               sequence.availableCount() == 0 &&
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
               entry->durationMs == 10000 &&
               sequence.count() == 1 &&
               sequence.availableCount() == 1 &&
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
        TestView time, date;
        registry.registerView("time", time);
        registry.registerView("date", date);
        date.setMode(ViewMode::Off);

        DisplaySequence sequence(registry);
        return sequence.addEntry("time", 10000) && sequence.addEntry("date", 5000) &&
               sequence.count() == 2 && sequence.availableCount() == 1 &&
               sequence.totalDurationMs() == 10000 && sequence.getEntry(1)->view == &date;
    }

    bool testAllDisabled()
    {
        ViewRegistry registry;
        TestView view;
        registry.registerView("time", view);
        view.setMode(ViewMode::Off);
        DisplaySequence sequence(registry);
        size_t index = 0;
        return sequence.addEntry("time", 10000) && sequence.availableCount() == 0 &&
               !sequence.findNextAvailableEntry(0, SequenceSelection::Manual, index) &&
               !sequence.findNextAvailableEntry(0, SequenceSelection::Automatic, index);
    }

    bool testNextAvailableEntry()
    {
        ViewRegistry registry;
        TestView time, date, indoor;
        registry.registerView("time", time);
        registry.registerView("date", date);
        registry.registerView("indoor", indoor);
        indoor.setMode(ViewMode::Manual);
        date.setMode(ViewMode::Off);
        DisplaySequence sequence(registry);
        size_t index = 0;
        constexpr auto automatic = SequenceSelection::Automatic;
        constexpr auto manual = SequenceSelection::Manual;
        if (!sequence.addEntry("date", 1000) || !sequence.addEntry("time", 0) ||
            !sequence.addEntry("time", 4000))
            return false;
        sequence.refreshManualFallbacks();
        if (!sequence.findNextAvailableEntry(0, automatic, index) || index != 2 ||
            !sequence.findNextAvailableEntry(0, manual, index) || index != 1 ||
            !sequence.findNextAvailableEntry(3, manual, index) ||
            sequence.getEntry(index)->view != &indoor)
            return false;

        time.setMode(ViewMode::Manual);
        if (sequence.findNextAvailableEntry(0, automatic, index))
            return false;
        time.setMode(ViewMode::Off);
        date.setMode(ViewMode::Manual);
        if (!sequence.findNextAvailableEntry(0, manual, index) || index != 0)
            return false;
        date.setMode(ViewMode::Auto);
        return sequence.findNextAvailableEntry(2, automatic, index) && index == 0;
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
            sequence.availableCount() != 0 ||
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

    bool testLiveReplacement()
    {
        ViewRegistry registry;
        TestView time, date, scrolling;
        registry.registerView("time", time);
        registry.registerView("date", date);
        registry.registerView("scrolling", scrolling);
        scrolling.setMode(ViewMode::Manual);
        DisplaySequence sequence(registry);
        sequence.addEntry("time", 1000);
        sequence.addEntry("time", 2000);
        sequence.addEntry("date", 3000);
        sequence.refreshManualFallbacks();
        DisplaySequenceConfig replacement{3, {{"date", 3000}, {"time", 2000}, {"time", 1000}}};
        size_t index = 0;
        if (!sequence.replace(replacement, 1, SequenceSelection::Automatic, index) ||
            index != 1 || sequence.getEntry(index)->durationMs != 2000)
            return false;

        replacement.entryCount = 1;
        if (sequence.replace(replacement, index, SequenceSelection::Automatic, index) ||
            !sequence.findNextAvailableEntry(index, SequenceSelection::Automatic, index) ||
            sequence.getEntry(index)->view != &date ||
            sequence.getEntry(1) != nullptr)
            return false;

        const size_t manual = DisplaySequence::MaxEntries + normalViewIndex("scrolling");
        replacement.entryCount = 2;
        replacement.entries[1] = {"scrolling", 0};
        return sequence.replace(replacement, manual, SequenceSelection::Manual, index) &&
               index == 1 && sequence.getEntry(index)->view == &scrolling &&
               sequence.getEntry(manual) == nullptr;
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
        "Manual and automatic eligibility",
        testNextAvailableEntry());

    passed &= report(
        "Unknown view",
        testUnknownView());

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

    passed &= report("Live sequence replacement", testLiveReplacement());
    return passed;
}

#endif
