#include "DisplaySequence.h"

DisplaySequence::DisplaySequence(
    const ViewRegistry& registry)
    : _registry(registry)
{
}

bool DisplaySequence::addEntry(
    const char* viewId,
    uint32_t durationMs,
    bool enabled)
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
    entry.enabled = enabled;
    entry.durationMs = durationMs;

    ++_count;

    return true;
}

const DisplaySequenceEntry* DisplaySequence::getEntry(
    size_t index) const
{
    if (index >= _count)
    {
        return nullptr;
    }

    return &_entries[index];
}

bool DisplaySequence::findNextEnabledEntry(
    size_t startIndex,
    SequenceSelection selection,
    size_t& resultIndex
) const
{
    const size_t count =
        _count;

    if (count == 0)
    {
        return false;
    }

    size_t index = startIndex % count;

    // Examine each sequence entry at most once.

    for (size_t i = 0; i < count; ++i)
    {
        const DisplaySequenceEntry* entry =
            getEntry(index);

        if (entry != nullptr &&
            entry->enabled &&
            entry->view != nullptr &&
            (selection == SequenceSelection::Manual || entry->durationMs > 0))
        {
            resultIndex = index;

            return true;
        }

        index = (index + 1) % count;
    }

    return false;
}

size_t DisplaySequence::count() const
{
    return _count;
}

size_t DisplaySequence::enabledCount() const
{
    size_t result = 0;

    for (size_t i = 0; i < _count; ++i)
    {
        if (_entries[i].enabled)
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
        if (_entries[i].enabled)
        {
            result += _entries[i].durationMs;
        }
    }

    return result;
}

bool DisplaySequence::isValid() const
{
    size_t firstIndex;
    return findNextEnabledEntry(0, SequenceSelection::Automatic, firstIndex);
}

void DisplaySequence::clear()
{
    for (size_t i = 0; i < _count; ++i)
    {
        _entries[i] = DisplaySequenceEntry{};
    }

    _count = 0;
}