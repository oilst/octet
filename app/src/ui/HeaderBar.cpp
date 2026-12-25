#include "ui/HeaderBar.h"
#include "plugin/KnobText.h"
#include "ui/Theme.h"
#include <cmath>

namespace octet {
namespace {

constexpr int kOneRowWidth = 1400;
constexpr int kUpdatesUntilNoAudio = 15;
constexpr double kTempoRange = kMaxTempo - kMinTempo;

double tempoAt(double position) {
    return std::round((kMinTempo + position * kTempoRange) * 10.0) / 10.0;
}

juce::String tempoText(double tempo) {
    const bool whole = std::abs(tempo - std::round(tempo)) < 0.05;
    return juce::String(tempo, whole ? 0 : 1) + " BPM";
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

// --- chip ---

void HeaderBar::Chip::setState(const juce::String& text, juce::Colour colour) {
    if (text == text_ && colour == colour_)
        return;
    text_ = text;
    colour_ = colour;
    setTitle(text);
    repaint();
}

void HeaderBar::Chip::paint(juce::Graphics& g) {
    auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(area, area.getHeight() * 0.5f);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area, area.getHeight() * 0.5f, 1.0f);
    area.removeFromLeft(static_cast<float>(theme::spaceM));
    g.setColour(colour_);
    g.fillEllipse(area.removeFromLeft(7.0f).withSizeKeepingCentre(7.0f, 7.0f));
    area.removeFromLeft(static_cast<float>(theme::spaceS + 1));
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeSmall, true));
    g.drawText(text_, area, juce::Justification::centredLeft, true);
}

// --- header ---

HeaderBar::HeaderBar(PluginProcessor& processor) : processor_(processor) {
    setTitle("Session");
    brand_.setText("octet", juce::dontSendNotification);
    brand_.setFont(theme::font(theme::typeBrand, true));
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
    for (const int bars : kBarChoices)
        bars_.addItem(juce::String(bars), bars);
    root_.setTitle("Root note of the scale");
    scaleType_.setTitle("Type of the scale");
    bars_.setTitle("Number of bars in the loop");
    meter_.setTitle("Output level");

    addChildComponent(session_);
    addChildComponent(startStop_);
    addChildComponent(tempo_);
    addChildComponent(hostTempo_);
    juce::Component* const visible[] = {&brand_,   &scaleLabel_, &root_,  &scaleType_,   &barsLabel_, &bars_,
                                        &backend_, &levelLabel_, &meter_, &engineState_, &modelState_};
    for (auto* component : visible)
        addAndMakeVisible(component);
    modelState_.setState("Model: not connected", theme::warning);
    modelState_.setTooltip(
        "This version cannot connect to a model. Examples and saved sessions play without it.");
    session_.setVisible(processor_.shell() != nullptr);
    connectControls();
    showTransport();
}

void HeaderBar::connectControls() {
    session_.setTooltip("New, Open, Save, recent sessions and audio settings");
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

    tempo_.setTitle("Tempo");
    tempo_.setTooltip("Tempo. Drag, use the arrow keys, or click the number to type it.");
    tempo_.setKeyStep(1.0 / kTempoRange);
    tempo_.textForPosition = [](double position) { return tempoText(tempoAt(position)); };
    tempo_.positionForText = [](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        return number ? std::optional((*number - kMinTempo) / kTempoRange) : std::nullopt;
    };
    tempo_.onChange = [this](double position) {
        processor_.editSession([&](SessionController& c) { c.setTempo(tempoAt(position)); });
    };
    tempo_.onReset = [this] {
        processor_.editSession([](SessionController& c) { c.setTempo(Session{}.tempo); });
    };

    root_.onChange = scaleType_.onChange = [this] {
        const Scale scale{root_.getSelectedId() - 1, static_cast<ScaleType>(scaleType_.getSelectedId() - 1)};
        processor_.editSession([&](SessionController& c) { c.setScale(scale); });
    };
    bars_.onChange = [this] {
        processor_.editSession([bars = bars_.getSelectedId()](SessionController& c) { c.setBars(bars); });
    };
    backend_.onClick = [this] { showBackendMenu(); };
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

void HeaderBar::setView(const SessionView& view) {
    view_ = view;
    tempo_.setPosition((view.tempo - kMinTempo) / kTempoRange);
    root_.setSelectedId(view.scale.root + 1, juce::dontSendNotification);
    scaleType_.setSelectedId(static_cast<int>(view.scale.type) + 1, juce::dontSendNotification);
    bars_.setSelectedId(view.bars, juce::dontSendNotification);
    showBackend();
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
    const auto change = [this, id] {
        processor_.editSession([&](SessionController& c) { c.setBackend(id); });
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
    juce::AlertWindow::showAsync(options, [self = SafePointer<HeaderBar>(this), change](int result) {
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
}

int HeaderBar::heightFor(int width) {
    return width >= kOneRowWidth ? theme::controlHeight : 2 * theme::controlHeight + theme::spaceM - 2;
}

void HeaderBar::layoutTransport(juce::Rectangle<int>& row) {
    brand_.setBounds(row.removeFromLeft(66));
    if (session_.isVisible()) {
        session_.setBounds(row.removeFromLeft(84));
        row.removeFromLeft(theme::spaceM);
    }
    if (startStop_.isVisible()) {
        startStop_.setBounds(row.removeFromLeft(72));
        row.removeFromLeft(theme::spaceM);
        tempo_.setBounds(row.removeFromLeft(202));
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
