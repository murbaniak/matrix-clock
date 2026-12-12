#pragma once

#include "View.h"
#include "../services/WiFiService.h"

class ProvisioningView final : public View
{
public:
    explicit ProvisioningView(WiFiService& wifi) : _wifi(wifi) {}

    const char* name() const override { return "Wi-Fi Setup"; }
    bool visible() const { return _wifi.provisioningVisible(); }
    void cancel() { _wifi.cancelProvisioning(); }
    void onEnter(uint64_t nowMs) override;
    void render(Graphics& graphics, uint64_t nowMs) override;

private:
    WiFiService& _wifi;
    WiFiService::Provisioning _phase = WiFiService::Provisioning::Inactive;
    uint64_t _phaseStartedMs = 0;
};
