#include "ui/UploadQuestion.h"
#include <utility>

namespace octet {
namespace {

constexpr int kPanelWidth = 480;
constexpr int kMargin = 16;
constexpr int kTitleHeight = 28;
constexpr int kCancelWidth = 88;
constexpr int kOnlyValuesWidth = 172;
constexpr int kSendAudioWidth = 112;

} // namespace

UploadQuestion::UploadQuestion()
    : isReturnDown([] { return juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey); }) {
    const juce::String title = "Send audio to the provider?";
    setTitle(title);
    // The Tab key stays in this window.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    juce::Component* const parts[] = {&title_, &text_, &cancel_, &onlyValues_, &sendAudio_};
    for (auto* part : parts)
        addAndMakeVisible(part);
    title_.setText({}, title);
    sendAudio_.setColour(juce::TextButton::buttonColourId, theme::accent);
    sendAudio_.setColour(juce::TextButton::textColourOffId, theme::onLight);
    connect(cancel_, UploadAnswer::cancel);
    connect(onlyValues_, UploadAnswer::onlyValues);
    connect(sendAudio_, UploadAnswer::sendAudio);
}

void UploadQuestion::connect(juce::TextButton& button, UploadAnswer answer) {
    button.onClick = [this, answer] { press(answer); };
}

void UploadQuestion::open(const juce::String& text, std::function<void(UploadAnswer)> onAnswer) {
    if (!isVisible())
        focusBefore_ = juce::Component::getCurrentlyFocusedComponent();
    onAnswer_ = std::move(onAnswer);
    text_.setText(text);
    earlyPress_.start(isReturnDown());
    resized();
    setVisible(true);
    if (sendAudio_.isShowing())
        sendAudio_.grabKeyboardFocus();
    text_.announce();
}

/// An early press must not send audio, and the question stays open.
void UploadQuestion::press(UploadAnswer answer) {
    if (isVisible() && !earlyPress_.isTooEarly())
        close(answer);
}

void UploadQuestion::close(UploadAnswer answer) {
    setVisible(false);
    if (onClose)
        onClose();
    if (focusBefore_ != nullptr && focusBefore_->isShowing())
        focusBefore_->grabKeyboardFocus();
    if (const auto onAnswer = std::exchange(onAnswer_, nullptr))
        onAnswer(answer);
}

/// A button with the focus uses the Return key itself.
bool UploadQuestion::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress(juce::KeyPress::returnKey))
        press(UploadAnswer::sendAudio);
    else if (key.isKeyCode(juce::KeyPress::escapeKey))
        close(UploadAnswer::cancel);
    else
        return false;
    return true;
}

bool UploadQuestion::keyStateChanged(bool) {
    earlyPress_.followReturnKey(isReturnDown());
    return false;
}

void UploadQuestion::resized() {
    const int textHeight = text_.heightFor(kPanelWidth - 2 * kMargin);
    const int height = 2 * kMargin + kTitleHeight + textHeight + kMargin + theme::controlHeight;
    panelArea_ = getLocalBounds().withSizeKeepingCentre(kPanelWidth, height);
    auto area = panelArea_.reduced(kMargin);
    title_.setBounds(area.removeFromTop(kTitleHeight));
    text_.setBounds(area.removeFromTop(textHeight));
    auto buttons = area.removeFromBottom(theme::controlHeight);
    sendAudio_.setBounds(buttons.removeFromRight(kSendAudioWidth));
    buttons.removeFromRight(theme::spaceM);
    onlyValues_.setBounds(buttons.removeFromRight(kOnlyValuesWidth));
    buttons.removeFromRight(theme::spaceM);
    cancel_.setBounds(buttons.removeFromRight(kCancelWidth));
}

void UploadQuestion::paint(juce::Graphics& g) {
    g.fillAll(theme::background.withAlpha(0.72f));
    const auto panel = panelArea_.toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(panel, theme::radiusL);
    g.setColour(theme::line.brighter(0.2f));
    g.drawRoundedRectangle(panel, theme::radiusL, 1.0f);
}

} // namespace octet
