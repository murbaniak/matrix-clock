#pragma once

#include "View.h"

#include "../events/EventListener.h"
#include "../app/AppEvents.h"
#include "../graphics/MatrixColor.h"

class DateView : public View, public EventListener
{
public:
    explicit DateView(
        const MatrixColor& color = MatrixColors::White
    );

    const char* name() const override;

    void onEvent(const Event& event) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    MatrixColor _color;

    AppEvents::DateTimePayload _dateTime{};
};