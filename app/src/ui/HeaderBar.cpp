#include "ui/HeaderBar.h"
#include "plugin/KnobText.h"
#include "plugin/TempoText.h"
#include "ui/Theme.h"
#include <cmath>

namespace octet {
namespace {

constexpr int kOneRowWidth = 1520;
constexpr int kNarrowWidth = 860; // below it, the name, the record button and the tempo are smaller
constexpr int kUpdatesUntilNoAudio = 15;
constexpr double kTempoRange = kMaxTempo - kMinTempo;

double tempoAt(double position) {
    return std::round((kMinTempo + position * kTempoRange) * 10.0) / 10.0;
}

juce::String tempoText(double tempo) {
    return tempoNumber(tempo) + " BPM";
}

juce::String capabilityText(const BackendCapabilities& capabilities) {
    juce::StringArray words;
    if (capabilities.pitched)
        words.add("pitched");
    if (capabilities.drums)
        words.add("drums");
    if (capabilities.samples)
        words.add("samples");
    if (capabilities.granular)
        words.add("granular");
    if (capabilities.effectTails)
        words.add("effect tails");
    return words.joinIntoString(", ");
}

juce::String backendLine(const BackendInfo& info) {
    return juce::String::fromUTF8(info.name.c_str()) + " " + juce::String::fromUTF8(info.version.c_str()) +
           ": " + capabilityText(info.capabilities);
}

void setUpLabel(juce::Label& label, const juce::String& text) {
    label.setText(text, juce::dontSendNotification);
    label.setFont(theme::font(theme::typeSmall, true));
    label.setColour(juce::Label::textColourId, theme::dim);
    label.setBorderSize({});
}

} // namespace

HeaderBar::HeaderBar(PluginProcessor& processor) : processor_(processor) {
    setTitle("Session");
    brand_.setText("GrooveLM", juce::dontSendNotification);
    brand_.setBorderSize({});
    setUpLabel(scaleLabel_, "Scale");
    setUpLabel(barsLabel_, "Bars");
    setUpLabel(levelLabel_, "Output");
    hostTempo_.setFont(theme::mono(theme::typeBody, true));
    hostTempo_.setBorderSize({});
    hostTempo_.setTooltip(
        "The host sets the tempo. Until the host gives one, the tempo of the session applies.");

    for (int note = 0; note < 12; ++note)
        root_.addItem(juce::String(noteName(note).data()), note + 1);
    for (int type = 0; type < kScaleTypeCount; ++type)
        scaleType_.addItem(juce::String(name(static_cast<ScaleType>(type)).data()), type + 1);
    showBars(Session{}.bars);
    root_.setTitle("Root note of the scale");
    scaleType_.setTitle("Type of the scale");
    bars_.setTitle("Number of bars in the loop");
    bars_.setTooltip("The maximum length of the tracks. A track can be shorter and repeats by itself.");
    meter_.setTitle("Output level");

    addChildComponent(session_);
    addChildComponent(startStop_);
    addChildComponent(record_);
    addChildComponent(tempo_);
    addChildComponent(hostTempo_);
    juce::Component* const visible[] = {&brand_,   &scaleLabel_, &root_,  &scaleType_,   &barsLabel_, &bars_,
                                        &backend_, &levelLabel_, &meter_, &engineState_, &modelState_};
    for (auto* component : visible)
        addAndMakeVisible(component);
    onQuestion = [](const juce::MessageBoxOptions& options, std::function<void(int)> onAnswer) {
        juce::AlertWindow::showAsync(options, std::move(onAnswer));
    };
    setModel({}, 0);
    session_.setVisible(processor_.shell() != nullptr);
    record_.setVisible(processor_.shell() != nullptr);
    connectControls();
    showTransport();
    showRecording();
}

void HeaderBar::connectControls() {
    session_.setTooltip("New, Open, Save, recent sessions, recording, audio settings and debug panel");
    session_.onClick = [this] {
        auto* shell = processor_.shell();
        if (shell == nullptr)
            return;
        auto menu = shell->createSessionMenu();
        menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&session_));
    };
    startStop_.setColour(juce::TextButton::buttonColourId, theme::accent);
    startStop_.setColour(juce::TextButton::textColourOffId, theme::onLight);
    startStop_.onClick = [this] { toggleTransport(); };
    record_.onClick = [this] {
        if (auto* shell = processor_.shell())
            shell->toggleRecording();
        showTransport();
        showRecording();
    };

    tempo_.setTitle("Tempo");
    tempo_.setKeyStep(1.0 / kTempoRange);
    tempo_.textForPosition = [](double position) { return tempoText(tempoAt(position)); };
    tempo_.positionForText = [](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        return number ? std::optional((*number - kMinTempo) / kTempoRange) : std::nullopt;
    };
    const auto setTempo = [this](double tempo) {
        if (isTempoLocked())
            showTempo(); // the control shows the new value already
        else
            editShownSession([&](SessionController& c) { c.setTempo(tempo); });
    };
    tempo_.onChange = [setTempo](double position) { setTempo(tempoAt(position)); };
    tempo_.onReset = [setTempo] { setTempo(Session{}.tempo); };

    root_.onChoice = scaleType_.onChoice = [this](int) {
        const Scale scale{root_.getSelectedId() - 1, static_cast<ScaleType>(scaleType_.getSelectedId() - 1)};
        editShownSession([&](SessionController& c) { c.setScale(scale); });
    };
    bars_.onChoice = [this](int bars) {
        editShownSession([&](SessionController& c) { c.setBars(bars); });
    };
    backend_.onClick = [this] { showBackendMenu(); };
    modelState_.onClick = [this] {
        if (onOpenModel)
            onOpenModel();
    };
}

template <typename Action> void HeaderBar::editShownSession(Action&& action) {
    editSession(view_.sessionNumber, std::forward<Action>(action));
}

/// Does nothing if a session with a different number is open.
template <typename Action> void HeaderBar::editSession(std::uint64_t sessionNumber, Action&& action) {
    bool isOpen = false;
    processor_.editParameter([&](SessionController& c) {
        isOpen = c.sessionNumber() == sessionNumber;
        if (isOpen)
            action(c);
    });
    if (isOpen)
        processor_.markProjectChanged();
}

void HeaderBar::toggleTransport() {
    if (!processor_.usesInternalTransport())
        return;
    auto& transport = processor_.transport();
    if (transport.isPlaying())
        transport.stop();
    else
        transport.play();
    showTransport();
}

/// The user cannot change the tempo during a recording (A4).
bool HeaderBar::isTempoLocked() const {
    const auto* shell = processor_.shell();
    return shell != nullptr && shell->recording().state != RecordingView::State::ready;
}

void HeaderBar::showTempo() {
    tempo_.setPosition((view_.tempo - kMinTempo) / kTempoRange);
}

/// The user can hold the control or type a value while the lock starts. A disabled control also gives the
/// focus to no component, and then no key goes to the editor (U6).
void HeaderBar::leaveTempo() {
    tempo_.cancelInteraction();
    showTempo();
    if (tempo_.hasKeyboardFocus(true))
        record_.grabKeyboardFocus();
}

void HeaderBar::showRecording() {
    if (const auto* shell = processor_.shell())
        record_.setView(shell->recording());
    const bool isLocked = isTempoLocked();
    if (isLocked && tempo_.isEnabled())
        leaveTempo();
    tempo_.setEnabled(!isLocked);
    tempo_.setTooltip(isLocked ? "The tempo is locked during a recording."
                               : "Tempo. Drag, use the arrow keys, or click the number to type it.");
}

void HeaderBar::setView(const SessionView& view) {
    if (view.sessionNumber != view_.sessionNumber) {
        tempo_.cancelInteraction();
        for (auto* box : {&root_, &scaleType_, &bars_})
            box->cancelChoice();
    }
    view_ = view;
    showTempo();
    showScale();
    showBars(view.bars);
    showBackend();
}

void HeaderBar::showScale() {
    if (!root_.hasNewChoice())
        root_.showId(view_.scale.root + 1);
    if (!scaleType_.hasNewChoice())
        scaleType_.showId(static_cast<int>(view_.scale.type) + 1);
}

/// The list has the 8 bars of an old session only until the user selects a different value.
void HeaderBar::showBars(int bars) {
    if (bars_.hasNewChoice())
        return;
    const bool needsLegacy = bars == kLegacyBars;
    if (bars_.getNumItems() == 0 || needsLegacy != (bars_.indexOfItemId(kLegacyBars) >= 0)) {
        bars_.clear(juce::dontSendNotification);
        for (const int choice : kBarChoices)
            bars_.addItem(juce::String(choice), choice);
        if (needsLegacy)
            bars_.addItem(juce::String(kLegacyBars), kLegacyBars);
    }
    bars_.showId(bars);
}

void HeaderBar::setModel(const ModelConnection::View& view, int waiting) {
    const auto state = modelState(view, waiting);
    modelState_.setState("Model: " + state.text, state.colour);
    modelState_.setTooltip(modelDetails(view, waiting) + " Click to open the model settings.");
}

void HeaderBar::showBackend() {
    if (view_.backendId == checkedBackend_)
        return;
    checkedBackend_ = view_.backendId;
    const auto id = juce::String::fromUTF8(view_.backendId.c_str());
    const auto* backend = processor_.registry().find(view_.backendId);
    if (backend == nullptr) {
        backendProblem_ = "The backend " + id + " is not installed. Select an installed backend.";
        backend_.setButtonText(id + " (missing)");
        backend_.setTooltip(backendProblem_);
    } else {
        const auto info = backend->info();
        backendProblem_ = juce::String::fromUTF8(backend->unavailableReason().c_str());
        backend_.setButtonText(juce::String::fromUTF8(info.name.c_str()));
        backend_.setTooltip("Sound backend. " + backendLine(info));
    }
    backend_.setTitle("Backend: " + backend_.getButtonText());
}

void HeaderBar::showBackendMenu() {
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader("Sound backend of the session");
    const SafePointer<HeaderBar> self(this);
    for (const auto* backend : processor_.registry().all()) {
        const auto info = backend->info();
        const bool isCurrent = info.id == view_.backendId;
        menu.addItem(backendLine(info), true, isCurrent, [self, info, isCurrent] {
            if (self != nullptr && !isCurrent)
                self->askToChangeBackend(info.id, juce::String::fromUTF8(info.name.c_str()));
        });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&backend_));
}

void HeaderBar::askToChangeBackend(const std::string& id, const juce::String& name) {
    // The host or the user can open a different session while the question is on the screen.
    const auto change = [this, id, session = view_.sessionNumber] {
        editSession(session, [&](SessionController& c) { c.setBackend(id); });
    };
    if (view_.tracks.empty())
        return change();
    const auto options =
        juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle("Change the backend to " + name + "?")
            .withMessage(
                "Each track keeps its prompt, title, notes and versions. A track without a version for " +
                name + " is silent until it gets a new sound. You can change back at any time.")
            .withButton(juce::MessageBoxButtonOptions("Change", 1).withPreferredAction())
            .withButton(
                juce::MessageBoxButtonOptions("Cancel", 0).withRole(juce::MessageBoxButtonRole::cancel))
            .withAssociatedComponent(this);
    onQuestion(options, [self = SafePointer<HeaderBar>(this), change](int result) {
        if (self != nullptr && result == 1)
            change();
    });
}

void HeaderBar::showTransport() {
    const bool internal = processor_.usesInternalTransport();
    const bool playing = processor_.transport().isPlaying();
    const auto text = playing ? juce::String("Stop") : juce::String("Start");
    if (startStop_.getButtonText() != text) {
        startStop_.setButtonText(text);
        startStop_.setTooltip(playing ? "Stops the loop" : "Plays the loop from the start");
        startStop_.setColour(juce::TextButton::buttonColourId, playing ? theme::text : theme::accent);
    }
    const auto tempo = processor_.hostTempo();
    hostTempo_.setText(tempo ? "Host " + tempoText(*tempo) : "No host tempo", juce::dontSendNotification);
    if (startStop_.isVisible() == internal && hostTempo_.isVisible() != internal)
        return;
    startStop_.setVisible(internal);
    tempo_.setVisible(internal);
    hostTempo_.setVisible(!internal);
    resized();
}

void HeaderBar::showEngineState() {
    const auto blocks = processor_.blockCount();
    updatesWithoutAudio_ = std::exchange(lastBlockCount_, blocks) == blocks ? updatesWithoutAudio_ + 1 : 0;
    if (backendProblem_.isNotEmpty()) {
        engineState_.setState("Engine: not available", theme::bad);
        engineState_.setTooltip(backendProblem_);
    } else if (view_.busy) {
        engineState_.setState("Engine: working", theme::busy);
        engineState_.setTooltip("The backend checks or loads a track. The other tracks play.");
    } else if (updatesWithoutAudio_ > kUpdatesUntilNoAudio) {
        engineState_.setState("Engine: no audio", theme::warning);
        engineState_.setTooltip(processor_.shell() != nullptr
                                    ? "No audio device runs. Open Session, then Audio settings."
                                    : "The host does not ask the plugin for audio at this time.");
    } else {
        engineState_.setState("Engine: running", theme::good);
        engineState_.setTooltip("The engine runs at " + juce::String(processor_.getSampleRate(), 0) + " Hz.");
    }
}

void HeaderBar::showPlayback(float mainPeak) {
    meter_.addPeak(mainPeak);
    showEngineState();
    showTransport();
    showRecording();
}

int HeaderBar::heightFor(int width) {
    return width >= kOneRowWidth ? theme::controlHeight : 2 * theme::controlHeight + theme::spaceM - 2;
}

void HeaderBar::layoutTransport(juce::Rectangle<int>& row) {
    const bool isNarrow = getWidth() < kNarrowWidth;
    brand_.setFont(theme::font(isNarrow ? theme::typeTitle : theme::typeBrand, true));
    brand_.setBounds(row.removeFromLeft(isNarrow ? 80 : 116));
    if (session_.isVisible()) {
        session_.setBounds(row.removeFromLeft(84));
        row.removeFromLeft(theme::spaceM);
    }
    if (startStop_.isVisible()) {
        startStop_.setBounds(row.removeFromLeft(72));
        row.removeFromLeft(theme::spaceM);
        if (record_.isVisible()) {
            record_.setBounds(
                row.removeFromLeft(isNarrow ? RecordButton::kNarrowWidth : RecordButton::kWidth));
            row.removeFromLeft(theme::spaceM);
        }
        tempo_.setBounds(row.removeFromLeft(isNarrow ? 154 : 202));
    } else {
        hostTempo_.setBounds(row.removeFromLeft(130));
    }
    row.removeFromLeft(theme::spaceL);
}

void HeaderBar::layoutSessionControls(juce::Rectangle<int>& row) {
    scaleLabel_.setBounds(row.removeFromLeft(36));
    root_.setBounds(row.removeFromLeft(58));
    row.removeFromLeft(theme::spaceS);
    scaleType_.setBounds(row.removeFromLeft(140));
    row.removeFromLeft(theme::spaceL);
    barsLabel_.setBounds(row.removeFromLeft(30));
    bars_.setBounds(row.removeFromLeft(52));
    row.removeFromLeft(theme::spaceL);
    backend_.setBounds(row.removeFromLeft(110));
    row.removeFromLeft(theme::spaceL);
}

void HeaderBar::layoutMeter(juce::Rectangle<int>& row) {
    const auto area = row.removeFromRight(juce::jmin(150, row.getWidth()));
    meter_.setBounds(area.withSizeKeepingCentre(area.getWidth(), 10));
    levelLabel_.setBounds(row.removeFromRight(46));
}

void HeaderBar::layoutState(juce::Rectangle<int>& row) {
    modelState_.setBounds(row.removeFromRight(152));
    row.removeFromRight(theme::spaceM);
    engineState_.setBounds(row.removeFromRight(142));
    row.removeFromRight(theme::spaceM);
}

void HeaderBar::resized() {
    auto area = getLocalBounds();
    auto top = area.removeFromTop(theme::controlHeight);
    auto bottom = area.removeFromBottom(theme::controlHeight);
    auto& second = heightFor(getWidth()) == theme::controlHeight ? top : bottom;
    layoutTransport(top);
    layoutState(top);
    layoutSessionControls(second);
    layoutMeter(second);
}

} // namespace octet
