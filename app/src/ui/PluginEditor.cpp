#include "ui/PluginEditor.h"
#include "ui/Theme.h"
#include <cmath>

namespace octet {
namespace {

constexpr int kUpdatesPerSecond = 30;
constexpr int kNoticeHeight = 34;

/// The step of the session loop at this position, or -1 if the transport is stopped.
int stepAt(double beat, int bars) {
    if (beat < 0.0)
        return -1;
    const double stepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
    return static_cast<int>(std::fmod(std::floor(beat * stepsPerBeat), bars * kStepsPerBar));
}

} // namespace

PluginEditor::NoticeBar::NoticeBar() {
    text_.setFont(theme::font(theme::typeSmall));
    text_.setMinimumHorizontalScale(0.9f);
    close_.onClick = [this] {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(text_);
    addAndMakeVisible(close_);
}

void PluginEditor::NoticeBar::setText(const juce::String& text) {
    text_.setText(text, juce::dontSendNotification);
    text_.setTooltip(text);
}

void PluginEditor::NoticeBar::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(theme::infoFill);
    g.fillRoundedRectangle(area, theme::radiusM);
    g.setColour(theme::infoLine);
    g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
}

void PluginEditor::NoticeBar::resized() {
    auto area = getLocalBounds().reduced(theme::spaceS);
    close_.setBounds(area.removeFromRight(64));
    text_.setBounds(area);
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : AudioProcessorEditor(processor), processor_(processor), actions_(processor, *this), header_(processor),
      pads_(actions_), side_(actions_) {
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);
    setTitle("Octet");
    addAndMakeVisible(header_);
    addChildComponent(notice_);
    addAndMakeVisible(pads_);
    addAndMakeVisible(side_);
    actions_.onSelectionChanged = [this] { selectionChanged_ = true; };
    notice_.onClose = [this] { processor_.setNotice({}); };

    setResizable(true, true);
    setResizeLimits(theme::minimumWidth, theme::minimumHeight, theme::maximumWidth, theme::maximumHeight);
    setSize(theme::defaultWidth, theme::defaultHeight);
    refreshView();
    startTimerHz(kUpdatesPerSecond);
}

PluginEditor::~PluginEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void PluginEditor::refreshView() {
    bool isNew = false;
    SessionView view;
    processor_.gate().tryRead([&](const SessionController& controller) {
        const bool busy = controller.isBusy();
        isNew = controller.revision() != seenRevision_ || busy != seenBusy_ || selectionChanged_;
        if (!isNew)
            return;
        seenRevision_ = controller.revision();
        seenBusy_ = busy;
        actions_.keepSelectionValid(controller.session());
        view = makeSessionView(controller, actions_.selected());
    });
    if (!isNew)
        return;

    const bool scroll = std::exchange(selectionChanged_, false);
    loopBars_ = view.bars;
    canUndoRemove_ = view.canUndoRemove;
    header_.setView(view);
    pads_.setView(view);
    side_.setView(view);
    if (scroll)
        pads_.scrollToSelected();
}

void PluginEditor::showNotice() {
    const auto text = processor_.notice();
    notice_.setText(text);
    if (notice_.isVisible() == text.isNotEmpty())
        return;
    notice_.setVisible(text.isNotEmpty());
    resized();
}

void PluginEditor::timerCallback() {
    refreshView();
    showNotice();
    auto& engine = processor_.engine();
    header_.showPlayback(engine.takeMainPeak());
    side_.addPeak(pads_.showPlayback(engine, stepAt(engine.playPosition(), loopBars_)));
}

void PluginEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
}

void PluginEditor::resized() {
    auto area = getLocalBounds().reduced(theme::spaceL - 2);
    header_.setBounds(area.removeFromTop(HeaderBar::heightFor(area.getWidth())));
    area.removeFromTop(theme::spaceM);
    if (notice_.isVisible()) {
        notice_.setBounds(area.removeFromTop(kNoticeHeight));
        area.removeFromTop(theme::spaceM);
    }
    side_.setBounds(area.removeFromRight(juce::jlimit(286, 400, area.getWidth() * 30 / 100)));
    area.removeFromRight(theme::spaceM);
    pads_.setBounds(area);
}

bool PluginEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress(juce::KeyPress::spaceKey) && processor_.usesInternalTransport()) {
        header_.toggleTransport();
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0) && canUndoRemove_) {
        actions_.undoRemove();
        return true;
    }
    return false; // the host can use all other keys
}

} // namespace octet
