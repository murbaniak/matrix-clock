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
    if (_count >= MaxEntries ||
        durationMs == 0)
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
    return enabledCount() > 0;
}

void DisplaySequence::clear()
{
    for (size_t i = 0; i < _count; ++i)
    {
        _entries[i] = DisplaySequenceEntry{};
    }

    _count = 0;
}