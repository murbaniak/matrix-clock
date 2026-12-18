#include "DisplaySequence.h"

DisplaySequence::DisplaySequence(
    const ViewRegistry& registry)
    : _registry(registry)
{
}

bool DisplaySequence::addEntry(
    const char* viewId,
    uint32_t durationMs)
{
    if (_count >= MaxEntries)
    {
        return false;
    }

    View* view = _registry.findView(viewId);

    if (view == nullptr)
    {
        return false;
    }

    DisplaySequenceEntry& entry = _entries[_count];

    entry.view = view;
    entry.durationMs = durationMs;

    ++_count;

    return true;
}

const DisplaySequenceEntry* DisplaySequence::getEntry(
    size_t index) const
{
    if (index < _count)
        return &_entries[index];
    if (index >= MaxEntries && index < MaxEntries + NormalViewCount)
    {
        const auto& entry = _manualFallbacks[index - MaxEntries];
        return entry.view ? &entry : nullptr;
    }
    return nullptr;
}

bool DisplaySequence::findNextAvailableEntry(
    size_t startIndex,
    SequenceSelection selection,
    size_t& resultIndex, const View* excluded
) const
{
    return findAvailableEntry(startIndex, selection, SequenceDirection::Forward, resultIndex, excluded);
}

bool DisplaySequence::findAvailableEntry(
    size_t startIndex, SequenceSelection selection, SequenceDirection direction,
    size_t& resultIndex, const View* excluded
) const
{
    // Fallback indices stay stable when an actual entry is appended.
    const size_t count = MaxEntries + NormalViewCount;
    const size_t step = direction == SequenceDirection::Forward ? 1 : count - 1;
    size_t index = startIndex % count;

    for (size_t i = 0; i < count; ++i, index = (index + step) % count)
    {
        const auto* entry = getEntry(index);
        if (!entry || !entry->view || entry->view == excluded || entry->view->mode() == ViewMode::Off ||
            (index >= MaxEntries && entry->view->mode() != ViewMode::Manual))
            continue;
        if (selection == SequenceSelection::Manual ||
            (entry->view->mode() == ViewMode::Auto && entry->durationMs > 0))
        {
            resultIndex = index;
            return true;
        }
    }
    return false;
}

bool DisplaySequence::replace(const DisplaySequenceConfig& config, size_t activeIndex,
                              SequenceSelection selection, size_t& matchedIndex)
{
    const auto* previous = getEntry(activeIndex);
    const auto active = previous ? *previous : DisplaySequenceEntry{};
    size_t occurrence = 0;
    size_t exactOccurrence = 0;
    for (size_t i = 0; i < activeIndex && i < _count; ++i)
    {
        if (_entries[i].view != active.view)
            continue;
        ++occurrence;
        if (_entries[i].durationMs == active.durationMs)
            ++exactOccurrence;
    }

    clear();
    size_t sameView = MaxEntries;
    size_t exact = MaxEntries;
    size_t matchingViews = 0;
    size_t matchingDurations = 0;
    for (size_t i = 0; i < config.entryCount; ++i)
    {
        const auto& entry = config.entries[i];
        if (!addEntry(entry.id, entry.durationMs) || _entries[_count - 1].view != active.view)
            continue;
        const bool samePosition = matchingViews++ == occurrence;
        const bool sameDuration = entry.durationMs == active.durationMs &&
                                  matchingDurations++ == exactOccurrence;
        if (active.view->mode() == ViewMode::Off ||
            (selection == SequenceSelection::Automatic &&
             (active.view->mode() != ViewMode::Auto || !entry.durationMs)))
            continue;
        if (samePosition)
            sameView = _count - 1;
        if (sameDuration)
            exact = _count - 1;
    }
    refreshManualFallbacks();
    if (exact < MaxEntries || sameView < MaxEntries)
    {
        matchedIndex = exact < MaxEntries ? exact : sameView;
        return true;
    }
    if (selection == SequenceSelection::Manual && active.view && active.view->mode() == ViewMode::Manual)
    {
        for (size_t i = 0; i < NormalViewCount; ++i)
            if (_manualFallbacks[i].view == active.view)
            {
                matchedIndex = MaxEntries + i;
                return true;
            }
    }
    return false;
}

size_t DisplaySequence::count() const
{
    return _count;
}

size_t DisplaySequence::availableCount() const
{
    size_t result = 0;

    for (size_t i = 0; i < _count; ++i)
    {
        if (_entries[i].view->mode() != ViewMode::Off)
        {
            ++result;
        }
    }

    return result;
}

uint64_t DisplaySequence::totalDurationMs() const
{
    uint64_t result = 0;

    for (size_t i = 0; i < _count; ++i)
    {
        if (_entries[i].view->mode() != ViewMode::Off)
        {
            result += _entries[i].durationMs;
        }
    }

    return result;
}

bool DisplaySequence::isValid() const
{
    return _count > 0;
}

void DisplaySequence::clear()
{
    for (size_t i = 0; i < _count; ++i)
    {
        _entries[i] = DisplaySequenceEntry{};
    }

    _count = 0;
    for (auto& entry : _manualFallbacks)
        entry = {};
}

void DisplaySequence::refreshManualFallbacks()
{
    for (size_t i = 0; i < NormalViewCount; ++i)
    {
        auto* view = _registry.findView(NormalViewIds[i]);
        bool present = false;
        for (size_t j = 0; j < _count; ++j)
            present |= _entries[j].view == view;
        _manualFallbacks[i].view = present ? nullptr : view;
    }
}
