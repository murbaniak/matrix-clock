#include "ValueEditor.h"

#include <algorithm>
#include <cstdio>

size_t ValueEditor::option(ChoiceValue value) const
{
    for (size_t i = 0; i < _binding->choiceCount; ++i)
        if (_binding->choices[i].value == value)
            return i;
    return _binding->choiceCount;
}

bool ValueEditor::begin(const EditorBinding& binding, const SettingValue& value)
{
    _binding = &binding;
    bool valid = false;
    switch (binding.type)
    {
        case EditorType::Boolean:
            valid = std::holds_alternative<bool>(value) && binding.onLabel && binding.offLabel;
            break;
        case EditorType::Enumeration:
            if (const auto* choice = std::get_if<ChoiceValue>(&value))
                valid = binding.choices && option(*choice) < binding.choiceCount;
            break;
        case EditorType::Numeric:
            if (const auto* numeric = std::get_if<uint32_t>(&value))
                valid = binding.increment && *numeric >= binding.minimum && *numeric <= binding.maximum;
            break;
    }
    if (!valid)
    {
        _binding = nullptr;
        return false;
    }
    _original = _draft = value;
    return true;
}

bool ValueEditor::move(bool increase, bool repeated)
{
    if (!_binding)
        return false;

    const auto before = _draft;
    switch (_binding->type)
    {
        case EditorType::Boolean:
            if (!repeated)
                _draft = !std::get<bool>(_draft);
            break;
        case EditorType::Enumeration:
        {
            const auto index = option(std::get<ChoiceValue>(_draft));
            const size_t count = _binding->choiceCount;
            const size_t next = increase ? (index + 1) % count : (index ? index - 1 : count - 1);
            _draft = _binding->choices[next].value;
            break;
        }
        case EditorType::Numeric:
        {
            const uint32_t value = std::get<uint32_t>(_draft);
            _draft = increase ? value + std::min(_binding->increment, _binding->maximum - value)
                              : value - std::min(_binding->increment, value - _binding->minimum);
            break;
        }
    }
    return _draft != before;
}

const char* ValueEditor::label(char* output, size_t size) const
{
    if (!_binding)
        return "";
    switch (_binding->type)
    {
        case EditorType::Boolean:
            return std::get<bool>(_draft) ? _binding->onLabel : _binding->offLabel;
        case EditorType::Enumeration:
            return _binding->choices[option(std::get<ChoiceValue>(_draft))].label;
        case EditorType::Numeric:
        {
            const auto value = std::get<uint32_t>(_draft);
            if (_binding->format)
                _binding->format(value, output, size);
            else
                std::snprintf(output, size, "%lu%s", static_cast<unsigned long>(value), _binding->units);
            return output;
        }
    }
    return "";
}

bool ActionConfirmation::confirm(bool longPress)
{
    if (!_binding || !_yes || longPress != _binding->requireLongSet ||
        (!_binding->execute && !_binding->local && _binding->operation == SystemOperation::None))
        return false;

    const auto execute = _binding->execute;
    cancel();
    if (execute)
        execute();
    return true;
}
