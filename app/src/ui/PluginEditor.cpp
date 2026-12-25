#include "ui/PluginEditor.h"
#include "ui/Theme.h"
#include <utility>

namespace octet {
namespace {

constexpr int kUpdatesPerSecond = 30;
constexpr int kNoticeHeight = 34; // with one line of text
constexpr int kCloseWidth = 64;

} // namespace

PluginEditor::NoticeBar::NoticeBar() {
    close_.onClick = [this] {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(text_);
    addAndMakeVisible(close_);
}

int PluginEditor::NoticeBar::heightFor(int width) const {
    const int textWidth = width - 2 * theme::spaceM - theme::spaceS - kCloseWidth;
    return juce::jmax(kNoticeHeight, text_.heightFor(textWidth) + 2 * theme::spaceM);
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
    const auto button = area.removeFromRight(kCloseWidth);
    close_.setBounds(button.withSizeKeepingCentre(kCloseWidth, kNoticeHeight - 2 * theme::spaceS));
    area = area.withTrimmedLeft(theme::spaceS).withTrimmedRight(theme::spaceM);
    text_.setBounds(area.withSizeKeepingCentre(area.getWidth(), text_.heightFor(area.getWidth())));
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : AudioProcessorEditor(processor), processor_(processor), watcher_(processor.connection()),
      actions_(processor, *this), header_(processor), pads_(actions_), side_(actions_),
      setup_(processor.connection()), presetName_(processor.presets()) {
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);
    setTitle("Octet");
    addAndMakeVisible(header_);
    addChildComponent(notice_);
    addAndMakeVisible(pads_);
    addAndMakeVisible(side_);
    addChildComponent(setup_);
    addChildComponent(presetName_);
    actions_.onSelectionChanged = [this] { selectionChanged_ = true; };
    actions_.onModelNeeded = header_.onOpenModel = [this] { openModelSetup(true); };
    actions_.onPresetSave = [this](Preset preset, const juce::String& proposal,
                                   const juce::String& description) {
        openPresetName(std::move(preset), proposal, description);
    };
    setup_.onClose = presetName_.onClose = [this] { setContentAccessible(true); };
    notice_.onClose = [this] { processor_.setNotice({}); };

    setResizable(true, true);
    setResizeLimits(theme::minimumWidth, theme::minimumHeight, theme::maximumWidth, theme::maximumHeight);
    setSize(theme::defaultWidth, theme::defaultHeight);
    refreshModel();
    refreshView();
    if (!model_.isSetUp) // the first run (M4, Q8)
        openModelSetup(processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone);
    startTimerHz(kUpdatesPerSecond);
}

PluginEditor::~PluginEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void PluginEditor::openModelSetup(bool takesFocus) {
    setContentAccessible(false);
    setup_.open(takesFocus);
}

void PluginEditor::openPresetName(Preset preset, const juce::String& proposal,
                                  const juce::String& description) {
    setContentAccessible(false);
    presetName_.open(std::move(preset), proposal, description);
}

juce::Component* PluginEditor::cover() {
    if (setup_.isVisible())
        return &setup_;
    return presetName_.isVisible() ? &presetName_ : nullptr;
}

/// A screen reader must not find the controls behind the model screen or the window for a preset.
void PluginEditor::setContentAccessible(bool isAccessible) {
    juce::Component* const content[] = {&header_, &notice_, &pads_, &side_};
    for (auto* component : content)
        component->setAccessible(isAccessible);
}

void PluginEditor::refreshModel() {
    const auto view = processor_.connection().view();
    int waiting = waitingForModel_;
    processor_.gate().tryRead([&](const SessionController& c) { waiting = c.waitingForModel(); });
    setup_.setView(view, waiting);
    if (view == model_ && waiting == waitingForModel_)
        return;
    model_ = view;
    waitingForModel_ = waiting;
    header_.setModel(view, waiting);
}

void PluginEditor::refreshView() {
    const bool withModel = hasModel(model_);
    bool isNew = false;
    SessionView view;
    processor_.gate().tryRead([&](const SessionController& controller) {
        const bool busy = controller.isBusy();
        isNew = controller.revision() != seenRevision_ || busy != seenBusy_ || withModel != seenModel_ ||
                selectionChanged_;
        if (!isNew)
            return;
        seenRevision_ = controller.revision();
        seenBusy_ = busy;
        seenModel_ = withModel;
        actions_.keepSelectionValid(controller.session());
        view = makeSessionView(controller, actions_.selected(), withModel);
    });
    if (!isNew)
        return;

    const bool scroll = std::exchange(selectionChanged_, false);
    canUndoRemove_ = view.canUndoRemove;
    header_.setView(view);
    pads_.setView(view);
    side_.setView(view);
    if (scroll)
        pads_.scrollToSelected();
}

void PluginEditor::showNotice() {
    const auto text = processor_.notice();
    if (notice_.text() == text)
        return;
    notice_.setText(text);
    notice_.setVisible(text.isNotEmpty());
    resized();
}

void PluginEditor::timerCallback() {
    refreshModel();
    refreshView();
    setup_.takeFocusIfNeeded();
    showNotice();
    auto& engine = processor_.engine();
    header_.showPlayback(engine.takeMainPeak());
    side_.addPeak(pads_.showPlayback(engine, engine.playPosition()));
}

void PluginEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
}

void PluginEditor::resized() {
    setup_.setBounds(getLocalBounds());
    presetName_.setBounds(getLocalBounds());
    auto area = getLocalBounds().reduced(theme::spaceL - 2);
    header_.setBounds(area.removeFromTop(HeaderBar::heightFor(area.getWidth())));
    area.removeFromTop(theme::spaceM);
    if (notice_.isVisible()) {
        notice_.setBounds(area.removeFromTop(notice_.heightFor(area.getWidth())));
        area.removeFromTop(theme::spaceM);
    }
    side_.setBounds(area.removeFromRight(juce::jlimit(286, 400, area.getWidth() * 30 / 100)));
    area.removeFromRight(theme::spaceM);
    pads_.setBounds(area);
}

bool PluginEditor::keyPressed(const juce::KeyPress& key) {
    if (auto* front = cover()) { // the shortcuts and the Tab key must not reach the content behind it
        const bool mustEnter = key.isKeyCode(juce::KeyPress::tabKey) && !front->hasKeyboardFocus(true);
        if (mustEnter)
            front->grabKeyboardFocus();
        return mustEnter;
    }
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
