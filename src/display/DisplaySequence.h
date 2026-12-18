#pragma once

#include <cstddef>
#include <cstdint>

#include "ViewRegistry.h"

#include "../config/DisplaySequenceConfig.h"

struct DisplaySequenceEntry
{
    View* view = nullptr;
    uint32_t durationMs = 0;
};

enum class SequenceSelection : uint8_t { Manual, Automatic };
enum class SequenceDirection : uint8_t { Forward, Backward };

class DisplaySequence
{
public:
    static constexpr size_t MaxEntries =
        ConfigurationLimits::MaxDisplaySequenceEntries;

    explicit DisplaySequence(
        const ViewRegistry& registry);

    bool addEntry(
        const char* viewId,
        uint32_t durationMs);

    const DisplaySequenceEntry* getEntry(
        size_t index) const;

    bool findNextAvailableEntry(
        size_t startIndex, SequenceSelection selection, size_t& resultIndex,
        const View* excluded = nullptr
    ) const;
    bool findAvailableEntry(
        size_t startIndex, SequenceSelection selection, SequenceDirection direction,
        size_t& resultIndex, const View* excluded = nullptr
    ) const;

    // Configuration has already been validated against this registry.
    bool replace(const DisplaySequenceConfig& config, size_t activeIndex,
                 SequenceSelection selection, size_t& matchedIndex);
    size_t count() const;

    size_t availableCount() const;

    uint64_t totalDurationMs() const;

    bool isValid() const;

    void clear();
    void refreshManualFallbacks();

    static constexpr size_t capacity()
    {
        return MaxEntries;
    }

private:
    const ViewRegistry& _registry;

    DisplaySequenceEntry _entries[MaxEntries]{};

    size_t _count = 0;
    DisplaySequenceEntry _manualFallbacks[NormalViewCount]{};
};
