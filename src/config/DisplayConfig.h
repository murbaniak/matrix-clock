#pragma once

#include "BrightnessConfig.h"
#include "DisplayPresenceConfig.h"
#include "DisplaySequenceConfig.h"
#include "ViewsConfig.h"

struct DisplayConfig
{
    uint32_t manualViewTimeoutMs = 5000;

    BrightnessConfig brightness;

    DisplayPresenceConfig presence;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};