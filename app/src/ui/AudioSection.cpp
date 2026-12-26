#include "ui/AudioSection.h"
#include "ui/Theme.h"
#include <utility>

namespace octet {
namespace {

constexpr int kStripHeight = 28;
constexpr int kMinimumTextHeight = 31; // two lines
constexpr int kMatchWidth = 48;
constexpr int kImitateWidth = 52;
constexpr int kRemoveWidth = 58;
constexpr int kModeButtons = 1; // the number of the radio group

} // namespace

bool AudioSection::ModeButton::keyPressed(const juce::KeyPress& key) {
    if (!isEnabled() || !key.isKeyCode(juce::KeyPress::returnKey) ||
        key.getModifiers().isAnyModifierKeyDown())
        return TextButton::keyPressed(key);
    if (onReturn)
        onReturn();
    return true;
}

AudioSection::AudioSection() {
    name_.setFont(theme::font(theme::typeSmall, true));
    name_.setBorderSize({});
    name_.setMinimumHorizontalScale(1.0f); // a long name loses its end, and its letters stay readable
    match_.setTooltip("Match: writes a new part that fits with the file.");
    imitate_.setTooltip("Imitate: comes as near to the sound and the notes of the file as the model can. The "
                        "result is not a copy.");
    remove_.setTooltip("Removes the file from this track.");
    connectMode(match_, AudioMode::match, AudioMode::imitate);
    connectMode(imitate_, AudioMode::imitate, AudioMode::match);
    remove_.onClick = [this] {
        if (onRemove)
            onRemove();
    };
    strip_.onStart = [this](double seconds) {
        if (onStartChange)
            onStartChange(seconds);
    };
    destination_.setColour(theme::dim);
    juce::Component* const parts[] = {&name_, &match_, &imitate_, &remove_, &strip_, &state_, &destination_};
    for (auto* part : parts)
        addAndMakeVisible(part);
    showMode(AudioMode::match);
}

void AudioSection::connectMode(ModeButton& button, AudioMode own, AudioMode other) {
    button.setRadioGroupId(kModeButtons, juce::dontSendNotification);
    button.onClick = [this, own] { changeMode(own); };
    button.onReturn = [this, &button, own, other] { changeMode(button.getToggleState() ? other : own); };
}

void AudioSection::changeMode(AudioMode mode) {
    showMode(mode);
    if (onModeChange)
        onModeChange(mode);
}

void AudioSection::showMode(AudioMode mode) {
    auto& on = mode == AudioMode::match ? match_ : imitate_;
    auto& off = mode == AudioMode::match ? imitate_ : match_;
    const bool hadFocus = off.hasKeyboardFocus(false);
    on.setToggleState(true, juce::dontSendNotification);
    off.setToggleState(false, juce::dontSendNotification);
    on.setWantsKeyboardFocus(true);
    if (hadFocus)
        on.grabKeyboardFocus();
    off.setWantsKeyboardFocus(false);
}

void AudioSection::setView(const AudioView& audio, const juce::String& trackName, bool isSameTrack) {
    name_.setText(audio.name, juce::dontSendNotification);
    name_.setTooltip(audio.name);
    name_.setTitle("Audio file: " + audio.name);
    match_.setTitle("Match the audio file, " + trackName);
    imitate_.setTitle("Imitate the audio file, " + trackName);
    remove_.setTitle("Remove the audio file, " + trackName);
    strip_.setTitle("Start of the clip, " + trackName);
    showMode(audio.mode);
    strip_.setAudio(audio);
    if (audio.isMeasuring && !(isMeasuring_ && isSameTrack)) {
        heldWidth_ = getWidth();
        heldHeight_ = isSameTrack && isVisible() ? textHeightFor(heldWidth_) : 0;
    }
    isMeasuring_ = audio.isMeasuring;
    showText(audio);
    announceNews(audio, isSameTrack);
    resized();
}

/// After a problem, the clip from before can still go to the model. The destination then stays visible.
void AudioSection::showText(const AudioView& audio) {
    if (audio.isMeasuring)
        state_.setText("GrooveLM measures the file...");
    else
        state_.setText(audio.problem, audio.problem.isEmpty() ? "" : "Error. ");
    state_.setVisible(state_.text().isNotEmpty());
    state_.setColour(audio.isMeasuring ? theme::busy : theme::bad);
    destination_.setText(audio.destination);
    destination_.setVisible(audio.hasClip && !audio.isMeasuring);
}

/// Each new start gives the same destination again, and a screen reader must not repeat it. It tells each
/// problem, and also that the problem is gone. A new file is always news, also if it is the same one again.
void AudioSection::announceNews(const AudioView& audio, bool isSameTrack) {
    const bool isProblem = audio.problem.isNotEmpty();
    if (audio.isMeasuring) {
        const bool isNewFile = audio.duration == 0.0;
        if (std::exchange(isLastNewsProblem_, false) || isNewFile)
            lastNews_.clear();
        return;
    }
    auto& block = isProblem ? state_ : destination_;
    isLastNewsProblem_ = isProblem;
    const auto news = audio.name + ": " + block.text();
    if (std::exchange(lastNews_, news) != news && isSameTrack)
        block.announce();
}

/// The user removed the file, or selected a track without one.
void AudioSection::visibilityChanged() {
    if (!isVisible())
        lastNews_.clear();
}

int AudioSection::textHeightFor(int width) const {
    const int stateHeight = state_.heightFor(width);
    const int destinationHeight = destination_.heightFor(width);
    const bool hasBoth = destination_.isVisible() && stateHeight > 0;
    const int height = hasBoth ? stateHeight + theme::spaceXs + destinationHeight
                               : juce::jmax(stateHeight, destinationHeight);
    return juce::jmax(kMinimumTextHeight, height);
}

int AudioSection::heightFor(int width) const {
    const bool isHeld = isMeasuring_ && width == heldWidth_;
    return theme::smallControlHeight + theme::spaceS + kStripHeight + theme::spaceS +
           juce::jmax(textHeightFor(width), isHeld ? heldHeight_ : 0);
}

void AudioSection::resized() {
    auto area = getLocalBounds();
    auto row = area.removeFromTop(theme::smallControlHeight);
    remove_.setBounds(row.removeFromRight(kRemoveWidth));
    row.removeFromRight(theme::spaceS);
    imitate_.setBounds(row.removeFromRight(kImitateWidth));
    match_.setBounds(row.removeFromRight(kMatchWidth));
    row.removeFromRight(theme::spaceS);
    name_.setBounds(row);
    area.removeFromTop(theme::spaceS);
    strip_.setBounds(area.removeFromTop(kStripHeight));
    area.removeFromTop(theme::spaceS);
    if (const int height = state_.heightFor(area.getWidth()); height > 0) {
        state_.setBounds(area.removeFromTop(height));
        area.removeFromTop(theme::spaceXs);
    } else {
        state_.setBounds({});
    }
    destination_.setBounds(area);
}

} // namespace octet
