#pragma once

#include "ViewAppearanceConfig.h"

struct SettingsMenuConfig
{
    uint32_t inactivityTimeoutMs = 60000;
    MatrixColor editingForegroundColor{255, 191, 0, 0};
    ViewAppearanceConfig appearance = ViewAppearanceConfig::overlay(MatrixColors::Cyan);
};
