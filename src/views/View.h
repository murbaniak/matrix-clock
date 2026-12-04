
#pragma once

#include <cstdint>

#include "../graphics/Graphics.h"
#include "../config/ViewAppearanceConfig.h"

class View
{
public:
    virtual ~View() = default;

    virtual const char* name() const = 0;

    MatrixColor backgroundColor() const
    {
        const auto* config = appearance();
        return config ? config->backgroundColor.scaled(config->backgroundBrightness)
                      : MatrixColors::Black;
    }

    virtual void onEnter(uint64_t nowMs)
    {
    }

    virtual void onExit(uint64_t nowMs)
    {
    }

    virtual void render(
        Graphics& graphics,
        uint64_t nowMs
    ) = 0;

protected:
    virtual const ViewAppearanceConfig* appearance() const { return nullptr; }

    MatrixColor foregroundColor() const
    {
        const auto* config = appearance();
        return config ? config->foregroundColor.scaled(config->foregroundBrightness)
                      : MatrixColors::White;
    }
};
