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
      actions_(processor, *this), header_(processor), pads_(actions_),
      sequencer_(actions_), side_(actions_), setup_(processor.connection()),
      presetName_(processor.presets()) {
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);
    setTitle("GrooveLM");
    addAndMakeVisible(header_);
    addChildComponent(notice_);
    addAndMakeVisible(pads_);
    addAndMakeVisible(sequencer_);
    addAndMakeVisible(side_);
    addChildComponent(setup_);
    addChildComponent(presetName_);
    addChildComponent(uploadQuestion_);
    // The Tab key goes from the pads to the sequencer and then to the side panel, which is above it.
    int focusOrder = 0;
    juce::Component* const inOrder[] = {&header_, &notice_, &pads_, &sequencer_, &side_};
    for (auto* component : inOrder)
        component->setExplicitFocusOrder(++focusOrder);
    actions_.onSelectionChanged = [this] { selectionChanged_ = true; };
    actions_.onStepSelected = [this] { stepChanged_ = true; };
    actions_.onKnobPageChanged = [this](std::uint64_t trackId) { showKnobPage(trackId); };
    sequencer_.setHidden(processor.isSequencerHidden());
    sequencer_.onHiddenChange = [this](bool isHidden) {
        processor_.setSequencerHidden(isHidden);
        sequencer_.setHidden(isHidden);
        resized();
    };
    actions_.onModelNeeded = header_.onOpenModel = [this] { openModelSetup(true); };
    actions_.onPresetSave = [this](Preset preset, const juce::String& proposal,
                                   const juce::String& description) {
        openPresetName(std::move(preset), proposal, description);
    };
    actions_.onUploadQuestion = [this](const juce::String& text,
                                       std::function<void(UploadAnswer)> onAnswer) {
        setContentAccessible(false);
        uploadQuestion_.open(text, std::move(onAnswer));
    };
    setup_.onClose = presetName_.onClose = uploadQuestion_.onClose = [this] { setContentAccessible(true); };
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
    if (uploadQuestion_.isVisible())
        return &uploadQuestion_;
    return presetName_.isVisible() ? &presetName_ : nullptr;
}

/// A screen reader must not find the controls behind the model screen, the window for a preset or the
/// question about the upload.
void PluginEditor::setContentAccessible(bool isAccessible) {
    juce::Component* const content[] = {&header_, &notice_, &pads_, &sequencer_, &side_};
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
    modelChanged_ |= view != model_;
    model_ = view;
    waitingForModel_ = waiting;
    header_.setModel(view, waiting);
}

void PluginEditor::refreshView() {
    bool isNew = false;
    bool mustCloseQuestion = false;
    SessionView view;
    processor_.gate().tryRead([&](const SessionController& controller) {
        const bool busy = controller.isBusy();
        isNew = controller.revision() != seenRevision_ || busy != seenBusy_ || modelChanged_ ||
                selectionChanged_ || stepChanged_;
        if (!isNew)
            return;
        seenRevision_ = controller.revision();
        seenBusy_ = busy;
        actions_.keepSelectionValid(controller);
        mustCloseQuestion = actions_.isQuestionOutOfDate(controller);
        view = makeSessionView(controller, actions_.selected(), model_);
    });
    if (!isNew)
        return;

    const bool scroll = std::exchange(selectionChanged_, false);
    stepChanged_ = false;
    modelChanged_ = false;
    header_.setView(view);
    pads_.setView(view);
    sequencer_.setView(view.sequencer);
    side_.setView(view);
    if (scroll)
        pads_.scrollToSelected();
    if (mustCloseQuestion)
        uploadQuestion_.cancel();
}

/// JUCE does not tell a screen reader about a new name. The strip of a pad does it itself, and a button gets
/// the focus (F7, U6).
void PluginEditor::showKnobPage(std::uint64_t trackId) {
    const juce::Component::SafePointer<juce::Component> focused(getCurrentlyFocusedComponent());
    const auto before = focused != nullptr ? focused->getTitle() : juce::String();
    pads_.showKnobPage(trackId);
    side_.showKnobPage(trackId);
    if (focused != nullptr && focused->hasKeyboardFocus(false) && focused->getTitle() != before)
        actions_.onNewTitle(*focused);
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
    const double beat = engine.playPosition();
    sequencer_.showPlayback(beat);
    side_.addPeak(pads_.showPlayback(engine, beat));
}

void PluginEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
}

void PluginEditor::resized() {
    setup_.setBounds(getLocalBounds());
    presetName_.setBounds(getLocalBounds());
    uploadQuestion_.setBounds(getLocalBounds());
    auto area = getLocalBounds().reduced(theme::spaceL - 2);
    header_.setBounds(area.removeFromTop(HeaderBar::heightFor(area.getWidth())));
    area.removeFromTop(theme::spaceM);
    if (notice_.isVisible()) {
        notice_.setBounds(area.removeFromTop(notice_.heightFor(area.getWidth())));
        area.removeFromTop(theme::spaceM);
    }
    side_.setBounds(area.removeFromRight(juce::jlimit(286, 400, area.getWidth() * 30 / 100)));
    area.removeFromRight(theme::spaceM);
    sequencer_.setBounds(area.removeFromBottom(sequencer_.heightFor(area.getHeight())));
    area.removeFromBottom(theme::spaceM);
    pads_.setBounds(area);
}

/// The user can write in the field, so the keys act only on its text.
bool PluginEditor::hasTextFieldFocus() {
    const auto* field = dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent());
    return field != nullptr && !field->isReadOnly();
}

/// Undo and redo of the session (F6). A text field has its own history, also if it is empty at this moment.
bool PluginEditor::useHistory(const juce::KeyPress& key) {
    constexpr int kCommand = juce::ModifierKeys::commandModifier;
    const bool isUndo = key == juce::KeyPress('z', kCommand, 0);
    const bool isRedo = key == juce::KeyPress('z', kCommand | juce::ModifierKeys::shiftModifier, 0);
    if (!isUndo && !isRedo)
        return false;
    if (hasTextFieldFocus())
        return true;
    return isUndo ? actions_.undo() : actions_.redo();
}

/// Copies or pastes the selected step (F6). The sequencer has the keys while its steps have the focus.
bool PluginEditor::useStepCopy(const juce::KeyPress& key) {
    const bool isCopy = isCopyKey(key);
    if (!isCopy && !isPasteKey(key))
        return false;
    if (hasTextFieldFocus())
        return true;
    return isCopy ? sequencer_.copySelectedStep() : sequencer_.pasteOnSelectedStep();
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
    return useHistory(key) || useStepCopy(key); // the host can use all other keys
}

} // namespace octet
