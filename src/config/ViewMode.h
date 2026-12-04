#pragma once

#include <cstdint>

enum class ViewMode : uint8_t { Auto, Manual, Off };

constexpr bool validViewMode(ViewMode mode) { return mode <= ViewMode::Off; }
