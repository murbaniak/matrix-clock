#include "MenuNavigation.h"

bool MenuNavigation::selectable(const MenuItem& item)
{
    return item.id && *item.id && item.label && *item.label &&
           (!item.available || item.available());
}

size_t MenuNavigation::firstAvailable(const MenuDefinition& menu)
{
    if (menu.items)
    {
        for (size_t i = 0; i < menu.count; ++i)
            if (selectable(menu.items[i]))
                return i;
    }
    return menu.count;
}

void MenuNavigation::reset(const MenuDefinition& root)
{
    _depth = 1;
    _levels[0] = {&root, firstAvailable(root)};
}

const MenuItem* MenuNavigation::selected() const
{
    if (_depth == 0)
        return nullptr;

    const auto& level = _levels[_depth - 1];
    return level.menu->items && level.selection < level.menu->count &&
           selectable(level.menu->items[level.selection])
        ? &level.menu->items[level.selection] : nullptr;
}

MenuResult MenuNavigation::move(bool previous)
{
    if (_depth == 0)
        return MenuResult::Unchanged;

    auto& level = _levels[_depth - 1];
    const auto& menu = *level.menu;
    if (!menu.items || menu.count == 0)
        return MenuResult::Unchanged;

    size_t index = level.selection;
    for (size_t i = 0; i < menu.count; ++i)
    {
        if (previous)
            index = index == 0 || index >= menu.count ? menu.count - 1 : index - 1;
        else
            index = index >= menu.count - 1 ? 0 : index + 1;

        if (selectable(menu.items[index]))
        {
            if (index == level.selection)
                return MenuResult::Unchanged;
            level.selection = index;
            return MenuResult::Changed;
        }
    }
    return MenuResult::Unchanged;
}

MenuResult MenuNavigation::activate()
{
    const auto* item = selected();
    if (!item)
        return MenuResult::Unchanged;

    if (item->type == MenuItemType::Action && item->action == MenuAction::Exit)
        return MenuResult::Exit;

    if (item->type != MenuItemType::Submenu || !item->submenu || _depth == MaxDepth)
        return MenuResult::Unavailable;

    _levels[_depth++] = {item->submenu, firstAvailable(*item->submenu)};
    return MenuResult::Changed;
}

MenuResult MenuNavigation::back()
{
    if (_depth <= 1)
        return MenuResult::Exit;

    --_depth;
    auto& parent = _levels[_depth - 1];
    if (!selected())
        parent.selection = firstAvailable(*parent.menu);
    return MenuResult::Changed;
}
