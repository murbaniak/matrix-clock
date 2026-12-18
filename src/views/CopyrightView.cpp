#include "CopyrightView.h"

CopyrightView::CopyrightView() : TextView(TextAccess::ReadOnly)
{
}

void CopyrightView::configure(const CopyrightViewConfig& config, uint64_t nowMs)
{
    applyConfiguration(config.text, config.appearance, config.mode, config.duration, nowMs);
}

const char* CopyrightView::name() const
{
    return "Copyright";
}
