#include "ui/RouteDetails.h"
#include "ui/RouteText.h"

namespace octet {
namespace {

constexpr int kGap = 10;
constexpr int kLabelWidth = 52;
constexpr int kKeyButtonWidth = 92;
constexpr int kMaximumModelWidth = 340;
constexpr juce::juce_wchar kPasswordCharacter = 0x2022;

/// Sets the bounds of a text in a column, and removes its area. A text that is empty takes no place.
void place(TextBlock& block, juce::Rectangle<int>& column, int gapAfter) {
    const int height = block.isVisible() ? block.heightFor(column.getWidth()) : 0;
    block.setBounds(column.removeFromTop(height));
    if (height > 0)
        column.removeFromTop(gapAfter);
}

/// A label in the centre of its row.
void placeLabel(TextBlock& label, juce::Rectangle<int> area) {
    label.setBounds(area.withSizeKeepingCentre(area.getWidth(), label.heightFor(area.getWidth())));
}

} // namespace

RouteDetails::RouteDetails(ModelConnection& connection) : connection_(connection) {
    juce::Component* const visible[] = {&title_, &state_, &stateText_, &text_, &privacy_};
    for (auto* component : visible)
        addAndMakeVisible(component);
    juce::Component* const hidden[] = {&toolText_, &keyLabel_,   &keyField_, &saveKey_,  &removeKey_,
                                       &keyNote_,  &modelLabel_, &model_,    &modelNote_};
    for (auto* component : hidden)
        addChildComponent(component);
    for (auto* label : {&keyLabel_, &modelLabel_})
        label->setColour(theme::dim);
    keyLabel_.setText({}, "API key");
    modelLabel_.setText({}, "Model");
    connectControls();
}

void RouteDetails::connectControls() {
    keyField_.setPasswordCharacter(kPasswordCharacter);
    keyField_.setFont(theme::font(theme::typeBody));
    keyField_.setIndents(theme::spaceM, 0);
    keyField_.setJustification(juce::Justification::centredLeft);
    keyField_.onReturnKey = [this] { saveKey(); };
    keyField_.onEscapeKey = [this] {
        if (onEscape)
            onEscape();
    };
    saveKey_.setTooltip("Puts the key into the keychain of macOS. The field is then empty again.");
    saveKey_.onClick = [this] { saveKey(); };
    removeKey_.onClick = [this] {
        clearKeyField();
        connection_.removeKey(route_);
    };
    model_.onClick = [this] {
        if (onSelectModel)
            onSelectModel();
    };
}

void RouteDetails::saveKey() {
    const auto key = keyField_.getText().toStdString();
    clearKeyField();
    connection_.saveKey(route_, key);
}

void RouteDetails::focusModel() {
    if (model_.isShowing())
        model_.grabKeyboardFocus();
}

// --- view ---

void RouteDetails::setView(Route route, const ModelConnection::View& view, int waiting, bool isChecking) {
    view_ = view;
    if (std::exchange(route_, route) != route) {
        clearKeyField(); // the key is for a different service
        const auto key = view_.keys.find(route);
        finishedKeyTasks_ = key != view_.keys.end() ? key->second.finishedTasks : 0;
    }
    showTexts();
    showState(waiting, isChecking);
    showKey();
    showModel();
}

void RouteDetails::showTexts() {
    const auto& text = textOf(route_);
    title_.setText({}, text.title);
    text_.setText(route_ == Route::agent && view_.startsAgentTool ? kOwnAgentDetails : text.details);
    const juce::String privacy(text.privacy);
    privacy_.setText(privacy, privacy.isEmpty() ? juce::String() : juce::String("Privacy. "));
    toolText_.setVisible(route_ == Route::agent);
    toolText_.setText(view_.isAgentInstalled ? "found on this computer."
                                             : "not found. Install Antigravity, then click Check again.",
                      "Agent tool: ");
    toolText_.setColour(view_.isAgentInstalled ? theme::text : theme::warning);
}

void RouteDetails::showState(int waiting, bool isChecking) {
    juce::String message;
    if (!isActive(view_, route_)) {
        state_.setState("State: not active", theme::dim);
    } else if (route_ == Route::none) {
        state_.setState("State: active", theme::good);
    } else if (isChecking) {
        state_.setState("State: checking", theme::busy);
    } else {
        const auto state = modelState(view_, waiting);
        state_.setState("State: " + state.text, state.colour);
        message = juce::String::fromUTF8(view_.status.message.c_str());
    }
    stateText_.setText(message);
}

void RouteDetails::showKey() {
    const auto found = view_.keys.find(route_);
    const bool isShown = found != view_.keys.end();
    juce::Component* const parts[] = {&keyLabel_, &keyField_, &saveKey_, &removeKey_, &keyNote_};
    for (auto* component : parts)
        component->setVisible(isShown);
    if (!isShown)
        return;
    const auto& key = found->second;
    const juce::String service(textOf(route_).title);
    keyField_.setTitle("API key for " + service);
    keyField_.setTextToShowWhenEmpty(key.isStored == true ? "Paste a new key" : "Paste your key", theme::dim);
    removeKey_.setTooltip("Removes the key for " + service + " from the keychain.");

    const bool isProblem = !key.isBusy && key.problem.isNotEmpty();
    juce::String note;
    if (key.isBusy)
        note = "GrooveLM waits for the keychain. macOS can ask for your permission. Select Allow there.";
    else if (isProblem)
        note = key.problem;
    else if (key.isStored)
        note = *key.isStored ? "The key is in the keychain." : "There is no key in the keychain.";
    keyNote_.setText(note, isProblem ? "Error. " : "");
    keyNote_.setColour(isProblem ? theme::bad : key.isBusy ? theme::busy : theme::text);
    if (std::exchange(finishedKeyTasks_, key.finishedTasks) != key.finishedTasks)
        keyNote_.announce();
    // The state must not tell the same thing again.
    if ((key.isStored == false && view_.status.state == ConnectionState::notConnected) ||
        (isProblem && stateText_.text() == key.problem))
        stateText_.setText({});
}

/// Only the provider that is active tells its models (M6).
void RouteDetails::showModel() {
    const auto offered = offeredModel(view_);
    const bool isShown = route_ != Route::none && isActive(view_, route_) &&
                         (view_.models.size() > 1 || (!offered && !view_.model.empty()));
    juce::Component* const parts[] = {&modelLabel_, &model_, &modelNote_};
    for (auto* component : parts)
        component->setVisible(isShown);
    if (!isShown)
        return;
    const auto name = modelName(view_);
    model_.setButtonText(name);
    model_.setTitle("Model for the next generations: " + name);
    model_.setTooltip(name + ". Click to select a different model.");
    const bool isTested = offered && offered->isTested;
    modelNote_.setColour(theme::warning);
    if (isTested)
        modelNote_.setText({});
    else if (offered)
        modelNote_.setText("A track can be bad, or the model can fail.", juce::String(kNotTestedText) + ". ");
    else
        modelNote_.setText("This model is not in the list of the provider at this time.");
}

// --- layout ---

/// The state is at the top, because it must be visible also if the rest scrolls.
void RouteDetails::layout(int width) {
    juce::Rectangle<int> column(width, 0x4000);
    auto top = column.removeFromTop(theme::controlHeight - theme::spaceS);
    const int stateWidth = juce::jmin(chipWidth(state_.getTitle()), top.getWidth() / 2);
    state_.setBounds(top.removeFromRight(stateWidth));
    top.removeFromRight(theme::spaceM);
    placeLabel(title_, top);
    column.removeFromTop(theme::spaceM);
    place(stateText_, column, kGap);
    place(text_, column, kGap);
    place(privacy_, column, kGap);
    place(toolText_, column, kGap);
    if (keyField_.isVisible())
        placeKey(column);
    if (model_.isVisible())
        placeModel(column);
    setSize(width, column.getY());
}

void RouteDetails::placeKey(juce::Rectangle<int>& column) {
    auto row = column.removeFromTop(theme::controlHeight);
    placeLabel(keyLabel_, row.removeFromLeft(kLabelWidth));
    removeKey_.setBounds(row.removeFromRight(kKeyButtonWidth));
    row.removeFromRight(theme::spaceS);
    saveKey_.setBounds(row.removeFromRight(kKeyButtonWidth));
    row.removeFromRight(theme::spaceS);
    keyField_.setBounds(row);
    column.removeFromTop(theme::spaceS);
    auto note = column.withTrimmedLeft(kLabelWidth);
    place(keyNote_, note, 0);
    column.setTop(note.getY() + kGap);
}

void RouteDetails::placeModel(juce::Rectangle<int>& column) {
    auto row = column.removeFromTop(theme::controlHeight);
    placeLabel(modelLabel_, row.removeFromLeft(kLabelWidth));
    model_.setBounds(row.withWidth(juce::jmin(kMaximumModelWidth, row.getWidth())));
    column.removeFromTop(theme::spaceS);
    auto note = column.withTrimmedLeft(kLabelWidth);
    place(modelNote_, note, 0);
    column.setTop(note.getY());
}

void RouteDetails::focusOfChildComponentChanged(FocusChangeType) {
    auto* viewport = findParentComponentOfClass<juce::Viewport>();
    const auto* focused = getCurrentlyFocusedComponent();
    if (viewport == nullptr || focused == nullptr || !isParentOf(focused))
        return;
    const auto area = getLocalArea(focused, focused->getLocalBounds()).expanded(0, theme::spaceM);
    const auto shown = viewport->getViewArea();
    if (area.getY() < shown.getY())
        viewport->setViewPosition(0, area.getY());
    else if (area.getBottom() > shown.getBottom())
        viewport->setViewPosition(0, area.getBottom() - shown.getHeight());
}

} // namespace octet
