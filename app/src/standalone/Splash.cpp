#include "standalone/Splash.h"
#include "BrandData.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr float kMarkSize = 400.0f;
constexpr float kMarkCentreX = 110.0f; // the left part of the ring is outside the window
constexpr int kTextX = 330;
constexpr int kTextWidth = SplashContent::kWidth - kTextX - 20;
constexpr float kNameSize = 42.0f;
constexpr double kMinimumSeconds = 1.6;

const juce::Colour kGlow{0xff33246b};
const juce::Colour kHand{0xffffa63d}; // the orange step of the logo

} // namespace

SplashContent::SplashContent(const juce::String& version)
    : version_(version),
      mark_(juce::Drawable::createFromImageData(BrandData::mark_svg, BrandData::mark_svgSize)) {
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
    setSize(kWidth, kHeight);
}

void SplashContent::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    const juce::Point<float> centre{kMarkCentreX, area.getCentreY()};
    g.fillAll(theme::background);
    g.setGradientFill({kGlow, centre, theme::background, centre.translated(kMarkSize, 0.0f), true});
    g.fillRect(area);
    if (mark_ != nullptr)
        mark_->drawWithin(g, juce::Rectangle<float>(kMarkSize, kMarkSize).withCentre(centre),
                          juce::RectanglePlacement::centred, 1.0f);

    juce::AttributedString name;
    name.append("Groove", theme::font(kNameSize, true), theme::text);
    name.append("LM", theme::font(kNameSize, true), kHand);
    name.draw(g, juce::Rectangle<int>(kTextX, 108, kTextWidth, 58).toFloat());

    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeTitle));
    g.drawText("The model starts.", kTextX, 172, kTextWidth, 22, juce::Justification::centredLeft);
    g.drawText("You take over.", kTextX, 194, kTextWidth, 22, juce::Justification::centredLeft);

    g.setColour(theme::dim);
    g.setFont(theme::mono(theme::typeSmall));
    g.drawText(version_, kTextX, kHeight - 38, kTextWidth, 18, juce::Justification::centredLeft);
}

Splash::Splash(const juce::String& version)
    : SplashScreen("GrooveLM", SplashContent::kWidth, SplashContent::kHeight, true), content_(version) {
    addAndMakeVisible(content_);
}

void Splash::finish() {
    toFront(false); // the main window opened after the splash screen
    deleteAfterDelay(juce::RelativeTime::seconds(kMinimumSeconds), true);
}

} // namespace octet
