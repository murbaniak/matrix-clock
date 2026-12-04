#pragma once

#include "View.h"
#include "../config/SettingsMenuConfig.h"
#include "../menu/MenuNavigation.h"

enum class MenuCommand : uint8_t { Previous, Next, Enter, Back };

class SettingsView : public View
{
public:
    const char* name() const override { return "Settings"; }
    void configure(const SettingsMenuConfig& config) { _config = config; }
    void onEnter(uint64_t nowMs) override;
    void render(Graphics& graphics, uint64_t nowMs) override;
    bool modalExpired(uint64_t nowMs) const override;
    MenuResult interact(MenuCommand command, uint64_t nowMs);

protected:
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    SettingsMenuConfig _config;
    MenuNavigation _navigation;
    uint64_t _lastInteractionMs = 0;
    bool _unavailable = false;
};
