#include "ui/AudioStrip.h"
#include "ui/AudioText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace octet {
namespace {

constexpr int kWaitMs = 300;
constexpr double kStepsPerSecond = 10.0; // the start is in steps of 0.1 s
constexpr double kArrowSeconds = 0.5;
constexpr double kPageSeconds = 5.0;
constexpr float kMinimumFrame = 4.0f;
constexpr float kFrameWidth = 1.5f;
/// A quiet file gets a larger picture, but silence stays a flat line.
constexpr float kLowestScale = 0.1f;

} // namespace

/// Gives a screen reader the times as text, and moves the start in seconds.
class AudioStrip::AccessibleStart final : public juce::AccessibilityValueInterface {
public:
    explicit AccessibleStart(AudioStrip& strip) : strip_(strip) {}
    bool isReadOnly() const override { return !strip_.isEnabled(); }
    double getCurrentValue() const override { return strip_.start_; }
    juce::String getCurrentValueAsString() const override { return strip_.valueText(); }
    void setValue(double seconds) override { strip_.moveTo(seconds); }
    void setValueAsString(const juce::String& seconds) override { setValue(seconds.getDoubleValue()); }
    AccessibleValueRange getRange() const override { return {{0.0, strip_.latestStart()}, kArrowSeconds}; }

private:
    AudioStrip& strip_;
};

AudioStrip::AudioStrip() {
    setWantsKeyboardFocus(true);
    setRepaintsOnMouseActivity(false);
    setEnabled(false);
}

void AudioStrip::setAudio(const AudioView& audio) {
    startOfView_ = audio.start;
    if (audio.name != name_ || audio.duration != duration_ || audio.overview != overview_) {
        wait_.stopTimer(); // the start belongs to the file before
        isDragged_ = false;
        name_ = audio.name;
        duration_ = audio.duration;
        overview_ = audio.overview;
        loudest_ = overview_.empty() ? 1.0f : *std::max_element(overview_.begin(), overview_.end());
        setEnabled(duration_ > 0.0);
        repaint();
    }
    showStartOfView();
}

double AudioStrip::latestStart() const {
    constexpr double kRounding = 1e-6;
    const double steps = std::floor((duration_ - kMinClipSeconds) * kStepsPerSecond + kRounding);
    return std::max(0.0, steps / kStepsPerSecond);
}

juce::String AudioStrip::valueText() const {
    return isEnabled() ? clipText(start_, duration_) : juce::String();
}

juce::String AudioStrip::getTooltip() {
    return isEnabled() ? "GrooveLM uses " + valueText() + ". Click or drag to move the start."
                       : juce::String();
}

void AudioStrip::moveTo(double seconds) {
    if (!isEnabled())
        return;
    const double before = start_;
    showStart(std::clamp(std::round(seconds * kStepsPerSecond) / kStepsPerSecond, 0.0, latestStart()));
    if (start_ != before)
        wait_.startTimer(kWaitMs);
}

void AudioStrip::showStart(double seconds) {
    if (std::exchange(start_, seconds) == seconds)
        return;
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void AudioStrip::showStartOfView() {
    if (!isDragged_ && !wait_.isTimerRunning())
        showStart(startOfView_);
}

void AudioStrip::sendStart() {
    if (!wait_.isTimerRunning())
        return;
    wait_.stopTimer();
    startOfView_ = start_; // the next view has it
    if (onStart)
        onStart(start_);
}

void AudioStrip::endInteraction() {
    isDragged_ = false;
    sendStart();
}

/// The start goes to the mouse, also in the frame: a click always does the same.
void AudioStrip::moveToMouse(const juce::MouseEvent& event) {
    moveTo(duration_ * event.position.x / std::max(1, getWidth()));
}

void AudioStrip::mouseDown(const juce::MouseEvent& event) {
    if (!isEnabled() || event.mods.isPopupMenu())
        return;
    isDragged_ = true;
    moveToMouse(event);
}

void AudioStrip::mouseDrag(const juce::MouseEvent& event) {
    if (isDragged_)
        moveToMouse(event);
}

void AudioStrip::mouseUp(const juce::MouseEvent&) {
    if (std::exchange(isDragged_, false))
        showStartOfView();
}

bool AudioStrip::keyPressed(const juce::KeyPress& key) {
    if (!isEnabled() || key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        moveTo(start_ - kArrowSeconds);
    else if (key.isKeyCode(juce::KeyPress::rightKey))
        moveTo(start_ + kArrowSeconds);
    else if (key.isKeyCode(juce::KeyPress::pageDownKey))
        moveTo(start_ - kPageSeconds);
    else if (key.isKeyCode(juce::KeyPress::pageUpKey))
        moveTo(start_ + kPageSeconds);
    else if (key.isKeyCode(juce::KeyPress::homeKey))
        moveTo(0.0);
    else if (key.isKeyCode(juce::KeyPress::endKey))
        moveTo(latestStart());
    else
        return false;
    return true;
}

/// The highest peak of the part of the file in this column.
float AudioStrip::peakOf(int column, int numColumns) const {
    const int count = static_cast<int>(overview_.size());
    const int first = column * count / numColumns;
    const int last = std::max(first + 1, (column + 1) * count / numColumns);
    return *std::max_element(overview_.begin() + first, overview_.begin() + last);
}

void AudioStrip::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    g.setColour(theme::groove);
    g.fillRoundedRectangle(area.reduced(0.5f), theme::radiusS);
    if (isEnabled() && !overview_.empty()) {
        const auto xOf = [&](double seconds) {
            return area.getWidth() * static_cast<float>(std::min(1.0, seconds / duration_));
        };
        const float left = std::min(xOf(start_), area.getWidth() - kMinimumFrame);
        const float right = std::max(xOf(start_ + kMaxClipSeconds), left + kMinimumFrame);
        const auto frame = area.withX(left).withRight(right);
        g.setColour(theme::accent.withAlpha(0.18f));
        g.fillRect(frame);
        const float scale = (area.getHeight() - 6.0f) / std::max(loudest_, kLowestScale);
        for (int x = 0; x < getWidth(); ++x) {
            const auto column = juce::Rectangle<float>(static_cast<float>(x), 0.0f, 1.0f, area.getHeight());
            g.setColour(frame.contains(column.getCentre()) ? theme::accent : theme::dim.withAlpha(0.5f));
            g.fillRect(column.withSizeKeepingCentre(1.0f, std::max(1.0f, peakOf(x, getWidth()) * scale)));
        }
        g.setColour(theme::text);
        g.drawRect(frame, kFrameWidth);
    }
    g.setColour(theme::line);
    g.drawRoundedRectangle(area.reduced(0.5f), theme::radiusS, 1.0f);
    drawFocus(g, *this, theme::radiusS);
}

std::unique_ptr<juce::AccessibilityHandler> AudioStrip::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::slider, juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces{std::make_unique<AccessibleStart>(*this)});
}

} // namespace octet
