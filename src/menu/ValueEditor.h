#pragma once

#include <cstddef>
#include "../config/SettingsTransaction.h"

enum class EditorType : uint8_t { Boolean, Enumeration, Numeric };

struct EditorChoice
{
    ChoiceValue value;
    const char* label;
};

struct EditorBinding
{
    SettingProperty property;
    EditorType type;
    const EditorChoice* choices = nullptr;
    size_t choiceCount = 0;
    uint32_t minimum = 0;
    uint32_t maximum = 0;
    uint32_t increment = 1;
    const char* units = "";
    const char* onLabel = "ON";
    const char* offLabel = "OFF";
    void (*format)(uint32_t value, char* output, size_t size) = nullptr;
    // Display-task preview only. A restore supplies the latest authoritative value.
    void (*preview)(const SettingValue& value, bool restore) = nullptr;
};

class ValueEditor
{
public:
    bool begin(const EditorBinding& binding, const SettingValue& value);
    bool move(bool increase, bool repeated);
    bool changed() const { return _binding && _original != _draft; }
    SettingChange change() const { return {_binding->property, _original, _draft}; }
    const SettingValue& draft() const { return _draft; }
    const char* label(char* output, size_t size) const;

private:
    size_t option(ChoiceValue value) const;
    const EditorBinding* _binding = nullptr;
    SettingValue _original{};
    SettingValue _draft{};
};

struct ConfirmationBinding
{
    const char* label;
    bool requireLongSet;
    void (*execute)() = nullptr;
    SystemOperation operation = SystemOperation::None;
    bool local = false;
};

class ActionConfirmation
{
public:
    void begin(const ConfirmationBinding& binding) { _binding = &binding; _yes = false; }
    void cancel() { _binding = nullptr; }
    bool select(bool yes) { const bool changed = _yes != yes; _yes = yes; return changed; }
    bool confirm(bool longPress);
    bool selectedYes() const { return _yes; }
    SystemOperation operation() const { return _binding ? _binding->operation : SystemOperation::None; }
    bool local() const { return _binding && _binding->local; }
    const char* label() const { return _binding ? _binding->label : ""; }

private:
    const ConfirmationBinding* _binding = nullptr;
    bool _yes = false;
};
