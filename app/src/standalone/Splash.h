// The splash screen of the standalone app. It is in front of the main window for a short time after the
// start.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

namespace octet {

/// The content of the splash screen. It does not open a window, so a test and octet_ui_snapshot can also draw
/// it.
class SplashContent final : public juce::Component {
public:
    static constexpr int kWidth = 600;
    static constexpr int kHeight = 340;

    explicit SplashContent(const juce::String& version);
    void paint(juce::Graphics&) override;

private:
    juce::String version_;
    std::unique_ptr<juce::Drawable> mark_;
};

/// The window. JUCE deletes it after deleteAfterDelay(), or when the app quits.
class Splash final : public juce::SplashScreen {
public:
    explicit Splash(const juce::String& version);
    /// The app is ready. The splash screen goes away after a short time, or at a click.
    void finish();

private:
    SplashContent content_;
};

} // namespace octet
