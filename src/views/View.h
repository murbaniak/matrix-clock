
#pragma once

#include <cstdint>

#include "../graphics/Graphics.h"

class View
{
public:
    virtual ~View() = default;

    virtual const char* name() const = 0;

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
};
