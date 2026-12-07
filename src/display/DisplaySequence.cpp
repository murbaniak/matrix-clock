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
    // Fallback indices stay stable when an actual entry is appended.
    const size_t count = MaxEntries + NormalViewCount;
    size_t index = startIndex % count;

    for (size_t i = 0; i < count; ++i, index = (index + 1) % count)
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