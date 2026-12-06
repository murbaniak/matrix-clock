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

// Only the schema 16 groups approved for writing. Other fields stay owner-owned.
struct ConfigurationEdit
{
    EditableSettings settings;
    ServicesConfig services;
};
