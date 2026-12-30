#pragma once

#include <array>
#include "SettingsTransaction.h"

using ConfigurationBootId = std::array<uint8_t, 16>;

struct ConfigurationRevision
{
    ConfigurationBootId boot{};
    uint32_t revision = 0;
};

enum class ConfigurationPersistence : uint8_t { Saved, Pending, Failed };
enum class ConfigurationRuntime : uint8_t { NoLiveChange, PendingHandoff, HandedOff };

struct ConfigurationSnapshot
{
    ApplicationConfig config;
    ConfigurationRevision revision;
    ConfigurationPersistence persistence = ConfigurationPersistence::Failed;
    ConfigurationRuntime runtime = ConfigurationRuntime::NoLiveChange;
    bool restartRequired = false;
};

// Only the configuration groups approved for writing. Other fields stay owner-owned.
struct ConfigurationEdit
{
    EditableSettings settings;
    ServicesConfig services;
};

enum class LedMatrixTestPattern : uint8_t;

struct DisplayNavigation
{
    const char* viewId = nullptr;
    uint8_t mode = 0;
    uint8_t outputBrightness = 0;
    uint8_t presence = 0;
    bool automatic = false;
    bool overlay = false;
    bool testActive = false;
    LedMatrixTestPattern testSelection{};
    LedMatrixTestPattern testPattern{};
    bool enabled = true;
    bool setEnabled = false; // Request only. Otherwise the navigation command advances the view.
};

struct DisplayTestCommand
{
    // None stops the current test; every other selection starts a test.
    LedMatrixTestPattern selection{};
};
