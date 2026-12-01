#pragma once

#include "../events/EventListener.h"
#include "DisplayEngine.h"

class DisplayController : public EventListener
{
public:
    explicit DisplayController(
        DisplayEngine& displayEngine
    );

    void onEvent(
        const Event& event
    ) override;

private:
    DisplayEngine& _displayEngine;
};