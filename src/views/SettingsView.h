#pragma once

#include "View.h"
#include "../config/BackgroundMenuSettings.h"
#include "../config/TemperatureForegroundMenu.h"
#include "../events/EventListener.h"
#include "../services/AmbientLightMeasurement.h"
#include "../services/IndoorTemperatureMeasurement.h"
#include "../config/SettingsMenuConfig.h"
#include "../menu/MenuNavigation.h"
#include "../menu/ValueEditor.h"

class SettingsMailbox;

enum class MenuCommand : uint8_t { Previous, Next, Enter, Back, HoldEnter };

class SettingsView : public View, public EventListener
{
public:
    const char* name() const override { return "Settings"; }
    void applyAppearanceSettings(const DisplayConfig& display);
    void applyConfig(const SettingsMenuConfig& config) { _config = config; }
    void configure(const SettingsMenuConfig& config, EditableSettings values = {},
                   SettingsMailbox* mailbox = nullptr);
    void onEvent(const Event& event) override;
    void onEnter(uint64_t nowMs) override;
    void setAddressProvider(uint32_t (*provider)()) { _localAddress = provider; }
    void setWiFiSetupRequester(bool (*request)()) { _requestWiFiSetup = request; }
    void onExit(uint64_t nowMs) override;
    void render(Graphics& graphics, uint64_t nowMs) override;
    bool modalExpired(uint64_t nowMs) const override;
    MenuResult interact(MenuCommand command, uint64_t nowMs, bool repeated = false);
    void receive(const SettingsResult& result, uint64_t nowMs);
    uint32_t editorGeneration() const { return _editorGeneration; }

protected:
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    enum class Mode : uint8_t { Navigate, Edit, Information, Confirm, Pending };

    void setMode(Mode mode, uint64_t nowMs);
    void cancelDraft();
    void feedback(const char* label, uint64_t nowMs);
    MenuResult navigate(MenuCommand command, uint64_t nowMs);
    void confirmEdit(uint64_t nowMs);
    bool submit(SettingsRequest request, uint64_t nowMs);

    std::array<BackgroundMenuSettings::Values, BackgroundMenuSettings::TargetCount> _backgroundSettings;
    std::array<TemperatureForegroundMenu::Values, 2> _temperatureForeground;
    EditorBinding _thresholdEditor{};
    SettingsMenuConfig _config;
    MenuNavigation _navigation;
    ValueEditor _editor;
    ActionConfirmation _confirmation;
    EditableSettings _values;
    AmbientLightMeasurement _ambient;
    IndoorTemperatureMeasurement _temperature;
    SettingsMailbox* _mailbox = nullptr;
    uint32_t (*_localAddress)() = nullptr;
    bool (*_requestWiFiSetup)() = nullptr;
    SystemOperation _pendingOperation = SystemOperation::None;
    const EditorBinding* _binding = nullptr;
    const char* _feedback = nullptr;
    uint64_t _lastInteractionMs = 0;
    uint32_t _editorGeneration = 0;
    uint32_t _nextRequest = 0;
    uint32_t _pendingRequest = 0;
    Mode _mode = Mode::Navigate;
};
