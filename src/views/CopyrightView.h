#pragma once

#include "TextView.h"
#include "../config/CopyrightViewConfig.h"

class CopyrightView : public TextView
{
public:
    static constexpr char Id[] = "copyright";

    CopyrightView();
    void configure(const CopyrightViewConfig& config, uint64_t nowMs = 0);
    const char* name() const override;
};
