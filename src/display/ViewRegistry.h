#pragma once

#include <cstddef>
#include <cstdint>

#include "../config/ConfigurationLimits.h"
#include "../views/View.h"

class ViewRegistry
{
public:
    static constexpr size_t MaxViews =
        ConfigurationLimits::MaxRegisteredViews;

    static constexpr size_t MaxIdLength =
        ConfigurationLimits::MaxViewIdLength;
        
    ViewRegistry() = default;

    ViewRegistry(const ViewRegistry&) = delete;
    ViewRegistry& operator=(const ViewRegistry&) = delete;

    bool registerView(const char* id, View& view);

    View* findView(const char* id) const;

    size_t count() const;
    View* firstAvailableView() const;

    static constexpr size_t capacity()
    {
        return MaxViews;
    }

private:
    struct Entry
    {
        char id[MaxIdLength + 1]{};

        View* view = nullptr;
    };

    Entry _entries[MaxViews]{};

    size_t _count = 0;
};