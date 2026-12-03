#pragma once

#include <cstddef>
#include <cstdint>

#include "ViewRegistry.h"

#include "../config/ConfigurationLimits.h"

struct DisplaySequenceEntry
{
    View* view = nullptr;
    bool enabled = true;
    uint32_t durationMs = 0;
};

enum class SequenceSelection : uint8_t { Manual, Automatic };

class DisplaySequence
{
public:
    static constexpr size_t MaxEntries =
        ConfigurationLimits::MaxDisplaySequenceEntries;

    explicit DisplaySequence(
        const ViewRegistry& registry);

    bool addEntry(
        const char* viewId,
        uint32_t durationMs,
        bool enabled = true);

    const DisplaySequenceEntry* getEntry(
        size_t index) const;

    bool findNextEnabledEntry(
        size_t startIndex, SequenceSelection selection, size_t& resultIndex
    ) const;

    size_t count() const;

    size_t enabledCount() const;

    uint64_t totalDurationMs() const;

    bool isValid() const;

    void clear();

    static constexpr size_t capacity()
    {
        return MaxEntries;
    }

private:
    const ViewRegistry& _registry;

    DisplaySequenceEntry _entries[MaxEntries]{};

    size_t _count = 0;
};