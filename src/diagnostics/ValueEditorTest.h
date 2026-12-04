#pragma once

#include "../menu/ValueEditor.h"
#include "../config/DeferredSave.h"
#include "../app/InputGestures.h"

namespace ValueEditorTest
{
    inline unsigned executions = 0;
    inline void execute() { ++executions; }

    inline bool editors()
    {
        ValueEditor editor;
        constexpr EditorBinding toggle{SettingProperty::BlinkColon, EditorType::Boolean};
        if (!editor.begin(toggle, true) || editor.changed() || editor.move(true, true) ||
            !editor.move(false, false) || !editor.changed() || std::get<bool>(editor.draft()) ||
            !editor.move(true, false) || editor.changed())
            return false;

        static constexpr EditorChoice choices[] = {{{3}, "ONE"}, {{7}, "TWO"}};
        constexpr EditorBinding enumeration{
            SettingProperty::BrightnessMode, EditorType::Enumeration, choices, 2
        };
        if (editor.begin(enumeration, ChoiceValue{0}) || !editor.begin(enumeration, ChoiceValue{3}) ||
            !editor.move(false, false) || std::get<ChoiceValue>(editor.draft()).code != 7 ||
            !editor.move(true, true) || editor.changed())
            return false;

        constexpr EditorBinding numeric{
            SettingProperty::ManualViewTimeout, EditorType::Numeric, nullptr, 0, 1, UINT32_MAX, 1000
        };
        return editor.begin(numeric, UINT32_MAX - 1U) && editor.move(true, true) &&
               std::get<uint32_t>(editor.draft()) == UINT32_MAX && !editor.move(true, true) &&
               editor.begin(numeric, uint32_t{10}) && editor.move(false, false) &&
               std::get<uint32_t>(editor.draft()) == 1 && !editor.move(false, false);
    }

    inline bool actions()
    {
        const ConfirmationBinding shortPress{"CONFIRM", false, execute};
        const ConfirmationBinding longPress{"HOLD SET", true, execute};
        ActionConfirmation confirmation;
        executions = 0;
        confirmation.begin(shortPress);
        if (confirmation.selectedYes() || confirmation.confirm(false) || !confirmation.select(true))
            return false;
        confirmation.cancel();
        if (confirmation.confirm(false))
            return false;
        confirmation.begin(shortPress);
        confirmation.select(true);
        if (confirmation.confirm(true) || !confirmation.confirm(false) || confirmation.confirm(false))
            return false;
        confirmation.begin(longPress);
        confirmation.select(true);
        return !confirmation.confirm(false) && confirmation.confirm(true) &&
               !confirmation.confirm(true) && executions == 2;
    }

    inline bool ownership()
    {
        InputGestures gestures;
        const uint64_t before = uint64_t{4} << 32;
        const uint64_t after = before + 1;
        DeferredSave save;
        save.schedule(UINT64_MAX - 99);
        save.schedule(0);
        return !save.ready(4999) && save.ready(5000) &&
               gestures.accepts({ButtonId::Plus, ButtonAction::Pressed}, before, false) &&
               !gestures.accepts({ButtonId::Plus, ButtonAction::Repeat}, after, false) &&
               inputAction({ButtonId::Set, ButtonAction::LongPress}, true, true) == InputAction::MenuHoldEnter;
    }

    inline bool run() { return editors() && actions() && ownership(); }
}
