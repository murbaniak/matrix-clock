#include "SettingsView.h"

#include <cstdio>
#include <cstring>
#include <Arduino.h>
#include "../app/SettingsMailbox.h"
#include "../app/AppEvents.h"
#include "../services/LocalAddress.h"
#include "AmbientLightText.h"
#include "TemperatureText.h"

namespace
{
    using Type = MenuItemType;

    constexpr EditorChoice BrightnessChoices[] = {
        {{static_cast<uint8_t>(BrightnessMode::Manual)}, "MANUAL"},
        {{static_cast<uint8_t>(BrightnessMode::Automatic)}, "AUTO"}
    };
    constexpr EditorBinding BrightnessEditor{
        SettingProperty::BrightnessMode, EditorType::Enumeration, BrightnessChoices, 2
    };
    void timeoutSeconds(uint32_t value, char* output, size_t size)
    {
        const unsigned long seconds = value / 1000;
        const unsigned long fraction = value % 1000;
        if (fraction)
            std::snprintf(output, size, "%lu.%03lus", seconds, fraction);
        else
            std::snprintf(output, size, "%lus", seconds);
    }

    constexpr EditorBinding TimeoutEditor{
        SettingProperty::ManualViewTimeout, EditorType::Numeric, nullptr, 0, 1, UINT32_MAX, 1000,
        "", "ON", "OFF", timeoutSeconds
    };
    constexpr EditorChoice TimeChoices[] = {{{0}, "12 HOUR"}, {{1}, "24 HOUR"}};
    constexpr EditorBinding TimeEditor{SettingProperty::TimeFormat, EditorType::Enumeration, TimeChoices, 2};
    constexpr EditorChoice TemperatureChoices[] = {
        {{static_cast<uint8_t>(TemperatureUnit::Celsius)}, "CELSIUS"},
        {{static_cast<uint8_t>(TemperatureUnit::Fahrenheit)}, "FAHRENHEIT"}
    };
    constexpr EditorChoice PressureChoices[] = {{{0}, "hPa"}, {{1}, "inHg"}};
    constexpr EditorBinding PressureUnitEditor{
        SettingProperty::PressureUnit, EditorType::Enumeration, PressureChoices, 2
    };
    constexpr EditorBinding TemperatureUnitEditor{
        SettingProperty::TemperatureUnit, EditorType::Enumeration, TemperatureChoices, 2
    };
    constexpr EditorBinding TemperatureEnabledEditor{SettingProperty::TemperatureEnabled, EditorType::Boolean};
    constexpr EditorChoice ViewModeChoices[] = {{{0}, "AUTO"}, {{1}, "MANUAL"}, {{2}, "OFF"}};
    constexpr EditorBinding ViewEditors[] = {
        {SettingProperty::ClockMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::DateMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::IndoorMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::OutdoorMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::TextMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::HumidityMode, EditorType::Enumeration, ViewModeChoices, 3},
        {SettingProperty::PressureMode, EditorType::Enumeration, ViewModeChoices, 3}
    };
    constexpr EditorBinding PresenceEnabledEditor{SettingProperty::PresenceEnabled, EditorType::Boolean};
    constexpr EditorBinding PresenceTimeoutEditor{
        SettingProperty::PresenceInactivityTimeout, EditorType::Numeric, nullptr, 0,
        PresenceConfig::MinInactivityTimeoutMs, PresenceConfig::MaxInactivityTimeoutMs, 30000,
        "", "ON", "OFF", timeoutSeconds
    };
    constexpr EditorChoice PresenceModeChoices[] = {
        {{static_cast<uint8_t>(PresenceInactiveMode::Dimmed)}, "DIMMED"},
        {{static_cast<uint8_t>(PresenceInactiveMode::Off)}, "OFF"}
    };
    constexpr EditorBinding PresenceModeEditor{
        SettingProperty::PresenceInactiveMode, EditorType::Enumeration, PresenceModeChoices, 2
    };
    constexpr EditorBinding PresenceDimEditor{
        SettingProperty::PresenceDimBrightness, EditorType::Numeric, nullptr, 0,
        PresenceConfig::MinDimBrightnessPercent, PresenceConfig::MaxDimBrightnessPercent, 5, "%"
    };
    constexpr EditorBinding AmbientEnabledEditor{SettingProperty::AmbientLightEnabled, EditorType::Boolean};

    bool presenceEnabled(const EditableSettings& values) { return values.presenceEnabled; }
    bool presenceDimming(const EditableSettings& values)
    {
        return values.presenceEnabled && values.presenceInactiveMode == PresenceInactiveMode::Dimmed;
    }

    constexpr ConfirmationBinding Restart{"RESTART", false, nullptr, SystemOperation::Restart};
    constexpr ConfirmationBinding Reset{"HOLD SET TO RESET", true, nullptr, SystemOperation::FactoryReset};
    constexpr ConfirmationBinding WiFiSetup{"WIFI SETUP", false, nullptr, SystemOperation::None, true};

    constexpr EditorChoice AppearanceColors[] = {
        {{0}, "BLACK"}, {{1}, "WHITE"}, {{2}, "RED"}, {{3}, "GREEN"}, {{4}, "BLUE"},
        {{5}, "YELLOW"}, {{6}, "CYAN"}, {{7}, "MAGENTA"}, {{8}, "ORANGE"}, {{CustomAppearanceColor}, "CUSTOM"}
    };
    constexpr EditorChoice BackgroundTypes[] = {{{0}, "SOLID"}, {{1}, "ANIMATED"}};
    constexpr auto EffectChoices = [] {
        std::array<EditorChoice, EffectRegistry::Count> choices{};
        for (uint8_t i = 0; i < choices.size(); ++i)
            choices[i] = {{i}, EffectRegistry::Effects[i].name};
        return choices;
    }();

    template<size_t Target>
    struct BackgroundMenu
    {
        using Field = BackgroundMenuSettings::Field;
        static constexpr SettingProperty binding(Field field) { return BackgroundMenuSettings::property(Target, field); }
        inline static constexpr EditorBinding TypeEditor{binding(Field::Type), EditorType::Enumeration, BackgroundTypes, 2};
        inline static constexpr EditorBinding SolidColor{binding(Field::SolidColor), EditorType::Enumeration, AppearanceColors, CustomAppearanceColor + 1};
        inline static constexpr EditorBinding SolidBrightness{binding(Field::SolidBrightness), EditorType::Numeric, nullptr, 0, 0, 255};
        inline static constexpr EditorBinding Effect{binding(Field::Effect), EditorType::Enumeration, EffectChoices.data(), EffectChoices.size()};
        inline static constexpr EditorBinding Primary{binding(Field::Primary), EditorType::Enumeration, AppearanceColors, CustomAppearanceColor + 1};
        inline static constexpr EditorBinding Secondary{binding(Field::Secondary), EditorType::Enumeration, AppearanceColors, CustomAppearanceColor + 1};
        inline static constexpr EditorBinding Brightness{binding(Field::Brightness), EditorType::Numeric, nullptr, 0, 0, 255};
        inline static constexpr EditorBinding Speed{binding(Field::Speed), EditorType::Numeric, nullptr, 0, 1, 100};
        inline static constexpr MenuItem Items[] = {
            {"type", "Background Type", Type::Enumeration, nullptr, MenuAction::None, nullptr, &TypeEditor},
            {"solidColor", "Solid Color", Type::Enumeration, nullptr, MenuAction::None, nullptr, &SolidColor},
            {"solidBrightness", "Solid Brightness", Type::Numeric, nullptr, MenuAction::None, nullptr, &SolidBrightness},
            {"effect", "Effect", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Effect},
            {"primary", "Primary Color", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Primary},
            {"secondary", "Secondary Color", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Secondary},
            {"brightness", "Animation Brightness", Type::Numeric, nullptr, MenuAction::None, nullptr, &Brightness},
            {"speed", "Speed", Type::Numeric, nullptr, MenuAction::None, nullptr, &Speed}
        };
        inline static constexpr MenuDefinition Definition{Items, sizeof(Items) / sizeof(Items[0])};
    };
    constexpr EditorBinding GlobalForegroundEnabled{SettingProperty::GlobalForegroundEnabled, EditorType::Boolean};
    constexpr EditorBinding GlobalForegroundColor{SettingProperty::GlobalForegroundColor, EditorType::Enumeration,
        AppearanceColors, CustomAppearanceColor + 1};
    constexpr EditorBinding GlobalForegroundBrightness{SettingProperty::GlobalForegroundBrightness, EditorType::Numeric,
        nullptr, 0, 0, 255};
    constexpr EditorBinding GlobalBackgroundEnabled{SettingProperty::GlobalBackgroundEnabled, EditorType::Boolean};
    constexpr MenuItem AppearanceItems[] = {
        {"foregroundEnabled", "Foreground Enabled", Type::Boolean, nullptr, MenuAction::None, nullptr, &GlobalForegroundEnabled},
        {"foregroundColor", "Foreground Color", Type::Enumeration, nullptr, MenuAction::None, nullptr, &GlobalForegroundColor},
        {"foregroundBrightness", "Foreground Brightness", Type::Numeric, nullptr, MenuAction::None, nullptr, &GlobalForegroundBrightness},
        {"backgroundEnabled", "Background Enabled", Type::Boolean, nullptr, MenuAction::None, nullptr, &GlobalBackgroundEnabled},
        {"background", "Background", Type::Submenu, &BackgroundMenu<0>::Definition}
    };
    constexpr MenuDefinition Appearance{AppearanceItems, sizeof(AppearanceItems) / sizeof(AppearanceItems[0])};
    bool canEditForegroundInheritance(const EditableSettings& values) { return !values.foregroundOverride(); }
    bool canEditBackgroundInheritance(const EditableSettings& values) { return !values.backgroundOverride(); }

    template<size_t N>
    constexpr MenuDefinition menu(const MenuItem (&items)[N])
    {
        return {items, N};
    }

    template<TemperatureUnit Unit>
    void formatThreshold(uint32_t offset, char* output, size_t size)
    {
        const auto celsius = (static_cast<int>(offset) + TemperatureForeground::Minimum) / 10.0;
        std::snprintf(output, size, "%.1f %s", Unit == TemperatureUnit::Fahrenheit ? celsius * 1.8 + 32 : celsius,
                      Unit == TemperatureUnit::Fahrenheit ? "F" : "C");
    }

    constexpr EditorChoice TemperatureForegroundModes[] = {{{0}, "FIXED"}, {{1}, "TEMPERATURE"}};

    template<size_t Target, unsigned Index>
    struct TemperatureAnchorMenu
    {
        inline static constexpr EditorBinding Threshold{TemperatureForegroundMenu::property(Target, 3 + 2 * Index),
            EditorType::Numeric};
        inline static constexpr EditorBinding Color{TemperatureForegroundMenu::property(Target, 4 + 2 * Index),
            EditorType::Enumeration, AppearanceColors, CustomAppearanceColor + 1};
        inline static constexpr MenuItem Items[] = {
            {"temperature", "Temperature", Type::Numeric, nullptr, MenuAction::None, nullptr, &Threshold},
            {"color", "Colour", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Color}
        };
        inline static constexpr auto Definition = menu(Items);
    };

    template<size_t Target>
    struct TemperatureForegroundChoices
    {
        inline static constexpr MenuItem Anchors[] = {
            {"anchor1", "Anchor 1", Type::Submenu, &TemperatureAnchorMenu<Target, 0>::Definition},
            {"anchor2", "Anchor 2", Type::Submenu, &TemperatureAnchorMenu<Target, 1>::Definition},
            {"anchor3", "Anchor 3", Type::Submenu, &TemperatureAnchorMenu<Target, 2>::Definition},
            {"anchor4", "Anchor 4", Type::Submenu, &TemperatureAnchorMenu<Target, 3>::Definition},
            {"anchor5", "Anchor 5", Type::Submenu, &TemperatureAnchorMenu<Target, 4>::Definition}
        };
        inline static constexpr auto Gradient = menu(Anchors);
        inline static constexpr EditorBinding Mode{TemperatureForegroundMenu::property(Target, 0),
            EditorType::Enumeration, TemperatureForegroundModes, 2};
        inline static constexpr EditorBinding Color{TemperatureForegroundMenu::property(Target, 1),
            EditorType::Enumeration, AppearanceColors, CustomAppearanceColor + 1};
        inline static constexpr EditorBinding Brightness{TemperatureForegroundMenu::property(Target, 2),
            EditorType::Numeric, nullptr, 0, 0, 255};
        inline static constexpr MenuItem Items[] = {
            {"mode", "Colour Mode", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Mode},
            {"fixed", "Fixed Colour", Type::Enumeration, nullptr, MenuAction::None, nullptr, &Color},
            {"brightness", "Brightness", Type::Numeric, nullptr, MenuAction::None, nullptr, &Brightness},
            {"gradient", "Gradient", Type::Submenu, &Gradient}
        };
        inline static constexpr auto Definition = menu(Items);
    };

    template<size_t Index>
    struct ViewMenu
    {
        inline static constexpr EditorBinding Foreground{
            static_cast<SettingProperty>(static_cast<unsigned>(SettingProperty::ClockForegroundGlobal) + Index),
            EditorType::Boolean};
        inline static constexpr EditorBinding Background{
            static_cast<SettingProperty>(static_cast<unsigned>(SettingProperty::ClockBackgroundGlobal) + Index),
            EditorType::Boolean};
        static bool canEditLocalBackground(const EditableSettings& values)
        {
            return !values.backgroundOverride() && !(values.backgroundFlags & (1U << Index));
        }
        static bool canEditTemperatureForeground(const EditableSettings& values)
        {
            return (Index == 2 || Index == 3) && !values.foregroundOverride() &&
                   !(values.foregroundFlags & (1U << Index));
        }
        inline static constexpr MenuItem Items[] = {
            {"mode", "Mode", Type::Enumeration, nullptr, MenuAction::None, nullptr, &ViewEditors[Index]},
            {"foregroundGlobal", "Foreground Global", Type::Boolean, nullptr, MenuAction::None,
                nullptr, &Foreground, nullptr, nullptr, canEditForegroundInheritance},
            {"backgroundGlobal", "Background Global", Type::Boolean, nullptr, MenuAction::None,
                nullptr, &Background, nullptr, nullptr, canEditBackgroundInheritance},
            {"background", "Background", Type::Submenu, &BackgroundMenu<Index + 1>::Definition,
                MenuAction::None, nullptr, nullptr, nullptr, nullptr, canEditLocalBackground},
            {"foreground", "Foreground", Type::Submenu, &TemperatureForegroundChoices<Index == 3 ? 1 : 0>::Definition,
                MenuAction::None, nullptr, nullptr, nullptr, nullptr, canEditTemperatureForeground}
        };
        inline static constexpr MenuDefinition Definition{Items, sizeof(Items) / sizeof(Items[0])};
    };

    constexpr MenuItem DisplayItems[] = {
        {"brightnessMode", "Brightness Mode", Type::Enumeration, nullptr, MenuAction::None,
         nullptr, &BrightnessEditor},
        {"manualViewTimeout", "Manual View Timeout", Type::Numeric, nullptr, MenuAction::None,
         nullptr, &TimeoutEditor},
        {"appearance", "Appearance", Type::Submenu, &Appearance}
    };
    constexpr MenuItem ViewItems[] = {
        {NormalViewIds[0], "Clock", Type::Submenu, &ViewMenu<0>::Definition},
        {NormalViewIds[1], "Date", Type::Submenu, &ViewMenu<1>::Definition},
        {NormalViewIds[2], "Indoor Temperature", Type::Submenu, &ViewMenu<2>::Definition},
        {NormalViewIds[3], "Outdoor Temperature", Type::Submenu, &ViewMenu<3>::Definition},
        {NormalViewIds[4], "Text", Type::Submenu, &ViewMenu<4>::Definition},
        {NormalViewIds[5], "Outdoor Humidity", Type::Submenu, &ViewMenu<5>::Definition},
        {NormalViewIds[6], "Atmospheric Pressure", Type::Submenu, &ViewMenu<6>::Definition}
    };
    constexpr MenuItem FormatItems[] = {
        {"timeFormat", "Time Format", Type::Enumeration, nullptr, MenuAction::None, nullptr, &TimeEditor},
        {"temperatureUnit", "Temperature Unit", Type::Enumeration, nullptr, MenuAction::None,
         nullptr, &TemperatureUnitEditor},
        {"pressureUnit", "Pressure Unit", Type::Enumeration, nullptr, MenuAction::None,
         nullptr, &PressureUnitEditor}
    };
    constexpr MenuItem PresenceItems[] = {
        {"presenceEnabled", "Enabled", Type::Boolean, nullptr, MenuAction::None, nullptr, &PresenceEnabledEditor},
        {"presenceTimeout", "Inactivity Timeout", Type::Numeric, nullptr, MenuAction::None,
         nullptr, &PresenceTimeoutEditor, nullptr, nullptr, presenceEnabled},
        {"presenceMode", "Inactive Mode", Type::Enumeration, nullptr, MenuAction::None,
         nullptr, &PresenceModeEditor, nullptr, nullptr, presenceEnabled},
        {"presenceDim", "Dim Brightness", Type::Numeric, nullptr, MenuAction::None,
         nullptr, &PresenceDimEditor, nullptr, nullptr, presenceDimming}
    };
    constexpr MenuItem AmbientItems[] = {
        {"ambientEnabled", "Enabled", Type::Boolean, nullptr, MenuAction::None, nullptr, &AmbientEnabledEditor},
        {"lightLevel", "Light Level", Type::Information}
    };
    constexpr MenuItem TemperatureItems[] = {
        {"temperatureEnabled", "Enabled", Type::Boolean, nullptr, MenuAction::None, nullptr, &TemperatureEnabledEditor},
        {"temperatureReading", "Temperature", Type::Information}
    };
    constexpr MenuItem SystemItems[] = {
        {"ipAddress", "IP Address", Type::Information},
        {"wifiSetup", "Wi-Fi Setup", Type::ConfirmedAction, nullptr, MenuAction::None, nullptr, nullptr, nullptr, &WiFiSetup},
        {"restart", "Restart", Type::ConfirmedAction, nullptr, MenuAction::None, nullptr, nullptr, nullptr, &Restart},
        {"factoryReset", "Factory Reset", Type::ConfirmedAction, nullptr, MenuAction::None, nullptr, nullptr, nullptr, &Reset},
        {"exit", "Exit", Type::Action, nullptr, MenuAction::Exit}
    };

    bool isIpItem(const MenuItem& item)
    {
        return std::strcmp(item.id, "ipAddress") == 0;
    }

    bool isLightLevelItem(const MenuItem& item)
    {
        return std::strcmp(item.id, "lightLevel") == 0;
    }

    bool isTemperatureReadingItem(const MenuItem& item)
    {
        return std::strcmp(item.id, "temperatureReading") == 0;
    }

    constexpr auto Display = menu(DisplayItems);
    constexpr auto Views = menu(ViewItems);
    constexpr auto Format = menu(FormatItems);
    constexpr auto Temperature = menu(TemperatureItems);
    constexpr auto Presence = menu(PresenceItems);
    constexpr auto Ambient = menu(AmbientItems);
    constexpr MenuItem SensorItems[] = {
        {"presence", "Presence", Type::Submenu, &Presence},
        {"ambientLight", "Ambient Light", Type::Submenu, &Ambient},
        {"temperature", "Temperature", Type::Submenu, &Temperature}
    };
    constexpr auto Sensors = menu(SensorItems);
    constexpr auto System = menu(SystemItems);
    constexpr MenuItem RootItems[] = {
        {"display", "Display", Type::Submenu, &Display},
        {"views", "Views", Type::Submenu, &Views},
        {"format", "Format", Type::Submenu, &Format},
        {"sensors", "Sensors", Type::Submenu, &Sensors},
        {"system", "System", Type::Submenu, &System}
    };
    constexpr auto Root = menu(RootItems);
}

void SettingsView::applyAppearanceSettings(const DisplayConfig& display)
{
    for (size_t i = 0; i < _backgroundSettings.size(); ++i)
        _backgroundSettings[i] = BackgroundMenuSettings::read(display, i);
    for (size_t i = 0; i < _temperatureForeground.size(); ++i)
        _temperatureForeground[i] = TemperatureForegroundMenu::read(display, i);
}

void SettingsView::configure(const SettingsMenuConfig& config, EditableSettings values,
                             SettingsMailbox* mailbox)
{
    _config = config;
    _values = values;
    _mailbox = mailbox;
}

void SettingsView::onEvent(const Event& event)
{
    if (event.id() == AppEvents::AmbientLightChanged)
        event.getPayload(_ambient);
    else if (event.id() == AppEvents::IndoorTemperatureChanged)
        event.getPayload(_temperature);
}

void SettingsView::onEnter(uint64_t nowMs)
{
    _navigation.reset(Root, &_values);
    _lastInteractionMs = nowMs;
    setMode(Mode::Navigate, nowMs);
}

void SettingsView::onExit(uint64_t nowMs)
{
    cancelDraft();
    setMode(Mode::Navigate, nowMs);
}

void SettingsView::cancelDraft()
{
    if (_binding && _binding->preview)
        _binding->preview(_values.get(_binding->property), true);
    _confirmation.cancel();
}

void SettingsView::setMode(Mode mode, uint64_t nowMs)
{
    _mode = mode;
    ++_editorGeneration;
    _feedback = nullptr;
    _scroller.activate(nowMs);
    if (mode == Mode::Navigate)
    {
        _binding = nullptr;
        _pendingRequest = 0;
        _pendingOperation = SystemOperation::None;
    }
}

void SettingsView::feedback(const char* label, uint64_t nowMs)
{
    if (_feedback != label)
    {
        _feedback = label;
        _scroller.activate(nowMs);
    }
}

bool SettingsView::modalExpired(uint64_t nowMs) const
{
    return nowMs - _lastInteractionMs >= _config.inactivityTimeoutMs;
}

MenuResult SettingsView::navigate(MenuCommand command, uint64_t nowMs)
{
    feedback(nullptr, nowMs);
    MenuResult result = MenuResult::Unchanged;
    switch (command)
    {
        case MenuCommand::Previous: result = _navigation.move(true); break;
        case MenuCommand::Next: result = _navigation.move(false); break;
        case MenuCommand::Back: result = _navigation.back(); break;
        case MenuCommand::Enter:
        {
            const auto* item = _navigation.selected();
            if (item && item->editor)
            {
                size_t target;
                BackgroundMenuSettings::Field field;
                const auto property = item->editor->property;
                const bool isBackground = BackgroundMenuSettings::decode(property, target, field);
                if (isBackground && target && (_values.backgroundOverride() ||
                    (_values.backgroundFlags & (1U << (target - 1)))))
                {
                    feedback("USING GLOBAL", nowMs);
                    return MenuResult::Unavailable;
                }
                size_t foregroundTarget;
                unsigned foregroundField;
                const bool isTemperature = TemperatureForegroundMenu::decode(property, foregroundTarget, foregroundField);
                auto* binding = item->editor;
                auto value = isBackground ? _backgroundSettings[target].get(field) : _values.get(property);
                if (isTemperature)
                {
                    if (_values.foregroundOverride() || (_values.foregroundFlags & (1U << (foregroundTarget + 2))))
                    {
                        feedback("USING GLOBAL", nowMs);
                        return MenuResult::Unavailable;
                    }
                    const auto& foreground = _temperatureForeground[foregroundTarget];
                    value = foreground.get(foregroundField);
                    if (foregroundField >= 3 && foregroundField % 2)
                    {
                        const auto index = (foregroundField - 3) / 2;
                        const auto& anchors = foreground.gradient.anchors;
                        _thresholdEditor = *binding;
                        _thresholdEditor.minimum = index == 0 ? 0 :
                            anchors[index - 1].tenthsC + 1 - TemperatureForeground::Minimum;
                        _thresholdEditor.maximum = (index + 1 == anchors.size() ? TemperatureForeground::Maximum :
                            anchors[index + 1].tenthsC - 1) - TemperatureForeground::Minimum;
                        _thresholdEditor.format = _values.temperatureUnit == TemperatureUnit::Fahrenheit
                            ? formatThreshold<TemperatureUnit::Fahrenheit> : formatThreshold<TemperatureUnit::Celsius>;
                        binding = &_thresholdEditor;
                    }
                }
                if (!_editor.begin(*binding, value))
                {
                    feedback("INVALID VALUE", nowMs);
                    return MenuResult::Unavailable;
                }
                _binding = binding;
                setMode(Mode::Edit, nowMs);
                return MenuResult::Changed;
            }
            if (item && item->type == Type::Information &&
                (item->information || isIpItem(*item) || isLightLevelItem(*item) || isTemperatureReadingItem(*item)))
            {
                setMode(Mode::Information, nowMs);
                return MenuResult::Changed;
            }
            if (item && item->type == Type::ConfirmedAction && item->confirmation)
            {
                _confirmation.begin(*item->confirmation);
                setMode(Mode::Confirm, nowMs);
                return MenuResult::Changed;
            }
            result = _navigation.activate();
            break;
        }
        case MenuCommand::HoldEnter: break;
    }

    if (result == MenuResult::Changed)
        _scroller.activate(nowMs);
    if (result == MenuResult::Unavailable)
        feedback("NOT AVAILABLE", nowMs);
    return result;
}

void SettingsView::confirmEdit(uint64_t nowMs)
{
    if (!_editor.changed())
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        return;
    }

    submit({0, _editor.change()}, nowMs);
}

bool SettingsView::submit(SettingsRequest request, uint64_t nowMs)
{
    if (++_nextRequest == 0)
        ++_nextRequest;
    request.id = _nextRequest;
    if (!_mailbox || !_mailbox->submit(request))
    {
        feedback("BUSY", nowMs);
        return false;
    }

    _pendingRequest = request.id;
    _pendingOperation = request.operation;
    setMode(Mode::Pending, nowMs);
    return true;
}

MenuResult SettingsView::interact(MenuCommand command, uint64_t nowMs, bool repeated)
{
    _lastInteractionMs = nowMs;
    if (_mode == Mode::Navigate)
        return navigate(command, nowMs);
    if (_mode == Mode::Pending)
        return MenuResult::Unchanged;

    if (command == MenuCommand::Back)
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        return MenuResult::Changed;
    }

    if (_mode == Mode::Confirm)
    {
        if (command == MenuCommand::Next || command == MenuCommand::Previous)
        {
            if (!repeated && _confirmation.select(!_confirmation.selectedYes()))
                _scroller.activate(nowMs);
        }
        else if (command == MenuCommand::Enter || command == MenuCommand::HoldEnter)
        {
            if (!_confirmation.selectedYes())
            {
                _confirmation.cancel();
                setMode(Mode::Navigate, nowMs);
            }
            else
            {
                const auto operation = _confirmation.operation();
                const bool local = _confirmation.local();
                if (!_confirmation.confirm(command == MenuCommand::HoldEnter))
                    return MenuResult::Unchanged;
                if (local)
                {
                    const bool requested = _requestWiFiSetup && _requestWiFiSetup();
                    setMode(Mode::Navigate, nowMs);
                    if (!requested)
                        feedback("BUSY", nowMs);
                }
                else if (!submit({0, {}, operation}, nowMs))
                {
                    setMode(Mode::Navigate, nowMs);
                    feedback("BUSY", nowMs);
                }
            }
        }
    }
    else if (_mode == Mode::Edit)
    {
        if (command == MenuCommand::Enter)
            confirmEdit(nowMs);
        else if ((command == MenuCommand::Next || command == MenuCommand::Previous) &&
                 _editor.move(command == MenuCommand::Previous, repeated))
        {
            feedback(nullptr, nowMs);
            if (_binding->preview)
                _binding->preview(_editor.draft(), false);
            _scroller.activate(nowMs);
        }
    }
    return MenuResult::Unchanged;
}

void SettingsView::receive(const SettingsResult& result, uint64_t nowMs)
{
    const auto* previousItem = _navigation.selected();
    if (_values.ambientLightEnabled != result.values.ambientLightEnabled)
        _ambient = {};
    if (_values.temperatureEnabled != result.values.temperatureEnabled)
        _temperature = {};
    _values = result.values;
    _navigation.reconcile();
    if (_navigation.selected() != previousItem)
        setMode(Mode::Navigate, nowMs);
    if (_mode != Mode::Pending || result.id != _pendingRequest)
        return;

    _pendingRequest = 0;
    if (_pendingOperation != SystemOperation::None)
    {
        setMode(Mode::Navigate, nowMs);
        feedback(result.status == ConfigurationUpdateResult::ResetPending ? "RESET INCOMPLETE" :
                 result.status == ConfigurationUpdateResult::Success ? "RESTARTING" : "SAVE FAILED", nowMs);
        return;
    }
    if (result.status == ConfigurationUpdateResult::Success)
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        feedback("APPLIED", nowMs);
    }
    else
    {
        if (_binding && _binding->preview)
            _binding->preview(_values.get(_binding->property), true);
        setMode(Mode::Edit, nowMs);
        if (result.status == ConfigurationUpdateResult::RevisionConflict)
            feedback("CONFLICT", nowMs);
        else if (result.status == ConfigurationUpdateResult::ValidationFailed)
            feedback("INVALID VALUE", nowMs);
        else
            feedback("UPDATE FAILED", nowMs);
    }
}

void SettingsView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto* item = _navigation.selected();
    const char* label = _feedback ? _feedback : item ? item->label : "EMPTY MENU";
    char content[64]{};
    char value[24]{};
    if (!_feedback)
    {
        if (_mode == Mode::Edit)
            std::snprintf(content, sizeof(content), "%s: %s", label, _editor.label(value, sizeof(value)));
        else if (_mode == Mode::Confirm)
            std::snprintf(content, sizeof(content), "%s: %s", _confirmation.label(),
                          _confirmation.selectedYes() ? "YES" : "NO");
        else if (_mode == Mode::Information && item)
        {
            if (isIpItem(*item))
                formatLocalAddress(_localAddress ? _localAddress() : 0, value, sizeof(value));
            else if (isLightLevelItem(*item))
                formatAmbientLight(_ambient, _values.ambientLightEnabled, _values.ambientLightStaleTimeoutMs,
                                   nowMs, value, sizeof(value));
            else if (isTemperatureReadingItem(*item))
                formatIndoorTemperature(_temperature, _values.temperatureEnabled, _values.temperatureStaleTimeoutMs,
                                        nowMs, _values.temperatureUnit, value, sizeof(value));
            else if (item->information)
                item->information(value, sizeof(value));
            std::snprintf(content, sizeof(content), "%s: %s", label, value);
        }
        else if (_mode == Mode::Pending)
            label = _pendingOperation == SystemOperation::FactoryReset ? "RESETTING" :
                    _pendingOperation == SystemOperation::Restart ? "SAVING" : "APPLYING";
    }

    const auto& appearance = _config.appearance;
    const auto color = _mode == Mode::Edit || _mode == Mode::Confirm || _mode == Mode::Pending
        ? _config.editingForegroundColor : appearance.foregroundColor;
    const ContentRun run{*content ? content : label, appearance.applyForeground(color)};
    graphics.drawContent(0, FrameBuffer::Width, (FrameBuffer::Height - graphics.getFontHeight()) / 2,
                         &run, 1, _scroller, appearance.presentation, nowMs);
}
