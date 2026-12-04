#include "ViewRegistry.h"

#include <cstring>

bool ViewRegistry::registerView(
    const char* id,
    View& view)
{
    // Validate identifier.

    if (id == nullptr || id[0] == '\0')
    {
        return false;
    }

    const size_t length = std::strlen(id);

    if (length > MaxIdLength)
    {
        return false;
    }

    // Check registry capacity.

    if (_count >= MaxViews)
    {
        return false;
    }

    // Reject duplicate identifiers and view instances.

    for (size_t i = 0; i < _count; ++i)
    {
        if (std::strcmp(_entries[i].id, id) == 0 ||
            _entries[i].view == &view)
        {
            return false;
        }
    }

    // Register the view.

    Entry& entry = _entries[_count];

    std::memcpy(entry.id, id, length + 1);

    entry.view = &view;

    ++_count;

    return true;
}

View* ViewRegistry::findView(
    const char* id) const
{
    if (id == nullptr || id[0] == '\0')
    {
        return nullptr;
    }

    for (size_t i = 0; i < _count; ++i)
    {
        if (std::strcmp(_entries[i].id, id) == 0)
        {
            return _entries[i].view;
        }
    }

    return nullptr;
}

size_t ViewRegistry::count() const
{
    return _count;
}

View* ViewRegistry::firstAvailableView() const
{
    for (size_t i = 0; i < _count; ++i)
        if (_entries[i].view && _entries[i].view->mode() != ViewMode::Off)
            return _entries[i].view;
    return nullptr;
}
