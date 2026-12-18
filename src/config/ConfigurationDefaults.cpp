#include "ConfigurationDefaults.h"

#include <cstring>

void ConfigurationDefaults::apply(
    ApplicationConfig& config,
    ConfigurationProfile profile
)
{
    config = ApplicationConfig{};
    config.sensors.presence.inactivityTimeoutMs = presenceInactivityTimeoutMs(profile);

    auto& display = config.display;
    display.brightness.mode = BrightnessMode::Manual;
    display.brightness.manualPercent = 80;
    display.brightness.automaticCorrectionPercent = 100;
    display.manualViewTimeoutMs = 5000;

    auto& views = display.views;
    views.setModes({ViewMode::Auto, ViewMode::Auto, ViewMode::Auto, ViewMode::Auto,
                    ViewMode::Off, ViewMode::Manual, ViewMode::Manual, ViewMode::Off});
    views.text.text[0] = '\0';

    auto& copyrightPresentation = views.copyright.appearance.presentation;
    copyrightPresentation.alignment = ContentAlignment::Left;
    copyrightPresentation.overflow = ContentOverflow::Scroll;
    copyrightPresentation.scrollMode = ScrollMode::Loop;

    // Retain the first four factory entries and clear the unused slots.
    display.sequence.entryCount = 4;
    for (size_t i = display.sequence.entryCount;
         i < ConfigurationLimits::MaxDisplaySequenceEntries; ++i)
    {
        display.sequence.entries[i] = {};
    }

    const auto setAnimationColors = [](BackgroundAnimationConfig& animation) {
        animation.primaryColor = MatrixColors::Black;
        animation.secondaryColor = MatrixColors::Black;
    };
    const auto setViewColors = [](ViewAppearanceConfig& appearance) {
        appearance.foregroundColor = MatrixColors::White;
        appearance.backgroundColor = MatrixColors::Black;
    };

    auto& appearance = display.appearance;
    appearance.foreground.color = MatrixColors::White;
    appearance.solid.color = MatrixColors::Black;
    appearance.backgroundType = BackgroundType::Solid;
    setAnimationColors(appearance.animation);
    for (auto* viewAppearance : views.appearances())
    {
        setViewColors(*viewAppearance);
        viewAppearance->backgroundType = BackgroundType::Solid;
        setAnimationColors(viewAppearance->animation);
    }
    setViewColors(display.overlays.brightness.appearance);
    setViewColors(display.overlays.settings.appearance);
    display.overlays.settings.appearance.foregroundColor = MatrixColors::Cyan;
    views.copyright.appearance.foregroundColor = display.overlays.settings.editingForegroundColor;

    for (auto* foreground : {&views.indoor.foreground, &views.outdoor.foreground})
    {
        foreground->temperatureDependent = false;
        for (auto& anchor : foreground->anchors)
            anchor.color = MatrixColors::White;
    }

    config.aux.shortPress.action = AuxAction::SelectView;
    std::strcpy(config.aux.shortPress.viewId, "copyright");

    if (profile == ConfigurationProfile::Wokwi)
    {
        applyWokwiOverrides(config);
    }
}

void ConfigurationDefaults::applyWokwiOverrides(
    ApplicationConfig& config
)
{
    auto& display = config.display;
    display.manualViewTimeoutMs = 4000;
    display.sequence.entries[0].durationMs = 6000;
    display.sequence.entries[1].durationMs = 3000;
    display.sequence.entries[2].durationMs = 3000;
    display.sequence.entries[3].durationMs = 3000;
}
