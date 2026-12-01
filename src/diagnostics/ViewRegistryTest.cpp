#include "ViewRegistryTest.h"

#include <Arduino.h>
#include <cstring>

#include "../display/ViewRegistry.h"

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
        Serial.printf(
            "[REGISTRY TEST] %-30s %s\r\n",
            name,
            passed ? "PASS" : "FAIL"
        );

        return passed;
    }

    bool testEmptyRegistry()
    {
        ViewRegistry registry;

        return registry.count() == 0 &&
               registry.findView("time") == nullptr;
    }

    bool testRegistration()
    {
        ViewRegistry registry;
        TestView view;

        return registry.registerView("time", view) &&
               registry.count() == 1 &&
               registry.findView("time") == &view;
    }

    bool testMultipleViews()
    {
        ViewRegistry registry;

        TestView time;
        TestView date;
        TestView settings;

        return registry.registerView("time", time) &&
               registry.registerView("date", date) &&
               registry.registerView("settings", settings) &&
               registry.count() == 3 &&
               registry.findView("time") == &time &&
               registry.findView("date") == &date &&
               registry.findView("settings") == &settings;
    }

    bool testDuplicateId()
    {
        ViewRegistry registry;

        TestView first;
        TestView second;

        return registry.registerView("time", first) &&
               !registry.registerView("time", second) &&
               registry.count() == 1 &&
               registry.findView("time") == &first;
    }

    bool testDuplicateInstance()
    {
        ViewRegistry registry;
        TestView view;

        return registry.registerView("time", view) &&
               !registry.registerView("clock", view) &&
               registry.count() == 1 &&
               registry.findView("clock") == nullptr;
    }

    bool testInvalidIds()
    {
        ViewRegistry registry;
        TestView view;

        char longId[ViewRegistry::MaxIdLength + 2];

        std::memset(longId, 'x', sizeof(longId) - 1);

        longId[sizeof(longId) - 1] = '\0';

        return !registry.registerView(nullptr, view) &&
               !registry.registerView("", view) &&
               !registry.registerView(longId, view) &&
               registry.count() == 0;
    }

    bool testMaximumIdLength()
    {
        ViewRegistry registry;
        TestView view;

        char id[ViewRegistry::MaxIdLength + 1];

        std::memset(id, 'x', sizeof(id) - 1);

        id[sizeof(id) - 1] = '\0';

        return registry.registerView(id, view) &&
               registry.findView(id) == &view;
    }

    bool testUnknownId()
    {
        ViewRegistry registry;
        TestView view;

        return registry.registerView("time", view) &&
               registry.findView("unknown") == nullptr &&
               registry.findView(nullptr) == nullptr &&
               registry.findView("") == nullptr;
    }

    bool testCaseSensitivity()
    {
        ViewRegistry registry;
        TestView view;

        return registry.registerView("time", view) &&
               registry.findView("time") == &view &&
               registry.findView("Time") == nullptr &&
               registry.findView("TIME") == nullptr;
    }

    bool testIdentifierOwnership()
    {
        ViewRegistry registry;
        TestView view;

        char id[] = "time";

        if (!registry.registerView(id, view))
        {
            return false;
        }

        // Modify the original identifier buffer.

        std::strcpy(id, "date");

        return registry.findView("time") == &view &&
               registry.findView("date") == nullptr;
    }

    bool testCapacity()
    {
        ViewRegistry registry;

        TestView views[ViewRegistry::MaxViews + 1];

        char id[16];

        for (size_t i = 0;
             i < ViewRegistry::MaxViews;
             ++i)
        {
            snprintf(
                id,
                sizeof(id),
                "view%u",
                static_cast<unsigned>(i)
            );

            if (!registry.registerView(id, views[i]))
            {
                return false;
            }
        }

        return registry.count() == ViewRegistry::MaxViews &&
               !registry.registerView(
                   "overflow",
                   views[ViewRegistry::MaxViews]
               ) &&
               registry.count() == ViewRegistry::MaxViews &&
               registry.findView("overflow") == nullptr;
    }
}

bool ViewRegistryTest::run()
{
    Serial.println();
    Serial.println("[REGISTRY TEST] Starting...");

    Serial.printf(
        "[REGISTRY TEST] Registry size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(ViewRegistry))
    );

    bool passed = true;

    passed &= report(
        "Empty registry",
        testEmptyRegistry());

    passed &= report(
        "View registration",
        testRegistration());

    passed &= report(
        "Multiple views",
        testMultipleViews());

    passed &= report(
        "Duplicate ID",
        testDuplicateId());

    passed &= report(
        "Duplicate instance",
        testDuplicateInstance());

    passed &= report(
        "Invalid identifiers",
        testInvalidIds());

    passed &= report(
        "Maximum ID length",
        testMaximumIdLength());

    passed &= report(
        "Unknown identifier",
        testUnknownId());

    passed &= report(
        "Case sensitivity",
        testCaseSensitivity());

    passed &= report(
        "Identifier ownership",
        testIdentifierOwnership());

    passed &= report(
        "Registry capacity",
        testCapacity());

    Serial.printf(
        "[REGISTRY TEST] Result: %s\r\n",
        passed ? "PASS" : "FAIL"
    );

    return passed;
}