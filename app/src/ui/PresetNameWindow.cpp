#include "ui/PresetNameWindow.h"
#include <utility>

namespace octet {
namespace {

constexpr int kMaximumNameLength = 60;
constexpr int kPanelWidth = 440;
constexpr int kMargin = 16;
constexpr int kButtonWidth = 104;
constexpr int kTitleHeight = 26;
constexpr int kDescriptionHeight = 18;
constexpr int kMessageHeight = 32; // two lines, so that the usual messages do not move the buttons
constexpr int kHeightWithoutMessage = 2 * kMargin + kTitleHeight + kDescriptionHeight + theme::spaceM +
                                      theme::labelHeight + theme::spaceS + theme::controlHeight +
                                      theme::spaceS + theme::spaceM + theme::controlHeight;
/// Longer than the time between the two clicks of a double-click.
constexpr juce::uint32 kPressPause = 500;
/// Longer than the slowest repeat of a key that the user holds (1.8 seconds in the settings of macOS). A host
/// can keep the event of the release, so the time must have an end.
constexpr juce::uint32 kHeldKeyPause = 2500;
constexpr const char* kFieldTitle = "Name of the preset";

} // namespace

PresetNameWindow::PresetNameWindow(const PresetStore& store)
    : isReturnDown([] { return juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey); }),
      store_(store) {
    setTitle("Save a preset");
    // The Tab key stays in this window.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    juce::Component* const parts[] = {&title_, &description_, &nameLabel_, &field_,
                                      &message_, &cancel_,     &save_};
    for (auto* part : parts)
        addAndMakeVisible(part);
    title_.setText({}, "Save a preset");
    description_.setColour(theme::dim);
    nameLabel_.setText(kFieldTitle, juce::dontSendNotification);
    nameLabel_.setFont(theme::font(theme::typeSmall, true));
    nameLabel_.setColour(juce::Label::textColourId, theme::dim);
    nameLabel_.setBorderSize({});
    nameLabel_.setAccessible(false); // the field has the same name

    field_.setTitle(kFieldTitle);
    field_.setInputRestrictions(kMaximumNameLength);
    field_.setFont(theme::font(theme::typeBody));
    field_.setIndents(theme::spaceM, theme::spaceS + 2);
    field_.onTextChange = [this] { nameChanged(); };
    field_.onReturnKey = [this] { save(); };
    field_.onEscapeKey = [this] { close(); };
    cancel_.onClick = [this] { close(); };
    save_.setColour(juce::TextButton::buttonColourId, theme::accent);
    save_.setColour(juce::TextButton::textColourOffId, theme::onLight);
    save_.onClick = [this] { save(); };
}

void PresetNameWindow::open(Preset preset, const juce::String& proposal, const juce::String& description) {
    if (!isVisible())
        focusBefore_ = juce::Component::getCurrentlyFocusedComponent();
    preset_ = std::move(preset);
    description_.setText(description);
    field_.clear(); // also the history, so undo cannot bring back the name of the preset before
    field_.setText(proposal, false);
    nameToReplace_.clear();
    nameChanged();
    setVisible(true);
    if (field_.isShowing())
        field_.grabKeyboardFocus();
    field_.selectAll();
}

void PresetNameWindow::close() {
    if (!isVisible())
        return;
    setVisible(false);
    preset_ = {};
    if (onClose)
        onClose();
    if (focusBefore_ != nullptr && focusBefore_->isShowing())
        focusBefore_->grabKeyboardFocus();
}

juce::String PresetNameWindow::name() const {
    return PresetStore::legalName(field_.getText());
}

void PresetNameWindow::nameChanged() {
    if (nameToReplace_.isNotEmpty() && name() == nameToReplace_)
        return;
    nameToReplace_.clear();
    showMessage(name().isEmpty() ? "Type a name." : "");
    showButton();
}

bool PresetNameWindow::isPressTooEarly() {
    const auto now = juce::Time::getMillisecondCounter();
    return now - std::exchange(lastPress_, now) < (isReturnHeld_ ? kHeldKeyPause : kPressPause);
}

/// JUCE tells a change of the text later, so this looks at the text again. The user can thus never replace a
/// file whose name was not in the message.
void PresetNameWindow::save() {
    const auto newName = name();
    if (!isVisible() || newName.isEmpty())
        return;
    if (store_.isFolder(newName)) {
        nameToReplace_.clear();
        showMessage("A folder has the name \"" + newName + "\". Type a different name.", theme::warning);
        showButton();
        return;
    }
    if (newName != nameToReplace_ && store_.exists(newName)) {
        nameToReplace_ = newName;
        lastPress_ = juce::Time::getMillisecondCounter();
        isReturnHeld_ = isReturnDown();
        showMessage("A preset with the name \"" + newName + "\" exists.", theme::warning);
        showButton();
        return;
    }
    // A key that repeats and a double-click must not answer a question that the user did not see.
    if (newName == nameToReplace_ && isPressTooEarly())
        return;
    if (store_.save(newName, writePreset(preset_)))
        close();
    else
        showMessage("Octet could not write the preset. Examine the free space and the permissions of the "
                    "folder.",
                    theme::bad);
}

void PresetNameWindow::showButton() {
    save_.setButtonText(nameToReplace_.isEmpty() ? "Save" : "Replace");
    save_.setEnabled(name().isNotEmpty());
}

void PresetNameWindow::showMessage(const juce::String& text, juce::Colour colour) {
    message_.setColour(colour);
    if (message_.text() == text)
        return;
    message_.setText(text);
    message_.announce();
    resized(); // a very long name needs more lines
    repaint();
}

bool PresetNameWindow::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::escapeKey))
        return false;
    close();
    return true;
}

bool PresetNameWindow::keyStateChanged(bool) {
    isReturnHeld_ = isReturnHeld_ && isReturnDown();
    return false;
}

void PresetNameWindow::mouseDown(const juce::MouseEvent& event) {
    if (!panelArea_.contains(event.getPosition()))
        close();
}

void PresetNameWindow::resized() {
    const int messageHeight = juce::jmax(kMessageHeight, message_.heightFor(kPanelWidth - 2 * kMargin));
    panelArea_ = getLocalBounds().withSizeKeepingCentre(kPanelWidth, kHeightWithoutMessage + messageHeight);
    auto area = panelArea_.reduced(kMargin);
    title_.setBounds(area.removeFromTop(kTitleHeight));
    description_.setBounds(area.removeFromTop(kDescriptionHeight));
    area.removeFromTop(theme::spaceM);
    nameLabel_.setBounds(area.removeFromTop(theme::labelHeight));
    area.removeFromTop(theme::spaceS);
    field_.setBounds(area.removeFromTop(theme::controlHeight));
    area.removeFromTop(theme::spaceS);
    message_.setBounds(area.removeFromTop(messageHeight));
    auto buttons = area.removeFromBottom(theme::controlHeight);
    save_.setBounds(buttons.removeFromRight(kButtonWidth));
    buttons.removeFromRight(theme::spaceM);
    cancel_.setBounds(buttons.removeFromRight(kButtonWidth));
}

void PresetNameWindow::paint(juce::Graphics& g) {
    g.fillAll(theme::background.withAlpha(0.72f));
    const auto panel = panelArea_.toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(panel, theme::radiusL);
    g.setColour(theme::line.brighter(0.2f));
    g.drawRoundedRectangle(panel, theme::radiusL, 1.0f);
}

} // namespace octet
