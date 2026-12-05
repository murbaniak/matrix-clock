#pragma once

#include <cstddef>
#include <cstdint>

enum class MenuItemType : uint8_t
{
    Submenu, Boolean, Enumeration, Numeric, Information, Action, ConfirmedAction
};

enum class MenuAction : uint8_t { None, Exit };
enum class MenuResult : uint8_t { Unchanged, Changed, Unavailable, Exit };

struct EditableSettings;
struct MenuDefinition;
struct EditorBinding;
struct ConfirmationBinding;

struct MenuItem
{
    const char* id;
    const char* label;
    MenuItemType type;
    const MenuDefinition* submenu = nullptr;
    MenuAction action = MenuAction::None;
    bool (*available)() = nullptr;
    const EditorBinding* editor = nullptr;
    void (*information)(char*, size_t) = nullptr;
    const ConfirmationBinding* confirmation = nullptr;
    bool (*visible)(const EditableSettings&) = nullptr;
};

struct MenuDefinition
{
    const MenuItem* items;
    size_t count;
};

class MenuNavigation
{
public:
    static constexpr size_t MaxDepth = 4;

    void reset(const MenuDefinition& root, const EditableSettings* values = nullptr);
    void reconcile();
    const MenuItem* selected() const;
    MenuResult move(bool previous);
    MenuResult activate();
    MenuResult back();

private:
    struct Level
    {
        const MenuDefinition* menu = nullptr;
        size_t selection = 0;
    };

    bool selectable(const MenuItem& item) const;
    size_t firstAvailable(const MenuDefinition& menu) const;
    const EditableSettings* _values = nullptr;
    Level _levels[MaxDepth]{};
    size_t _depth = 0;
};
