#include "ui/SidePanel.h"
#include "plugin/KnobText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr int kKnobHeight = 112;
constexpr int kKnobPagesHeight = 20;
/// From this height of the visible part, all buttons "Lock" are visible with the usual rows of the prompt.
constexpr int kUsualHeight = 416;
constexpr int kMinimumCodeHeight = 110;
constexpr int kMeterWidth = 12;
constexpr int kMixLabelWidth = 52;

juce::String panText(double position) {
    const int amount = juce::roundToInt((position * 2.0 - 1.0) * 100.0);
    return amount == 0 ? juce::String("centre")
                       : juce::String(std::abs(amount)) + (amount < 0 ? " left" : " right");
}

std::optional<double> panFromText(const juce::String& text) {
    const auto number = parseNumber(text.toStdString());
    if (!number)
        return text.trim().startsWithIgnoreCase("c") ? std::optional(0.5) : std::nullopt;
    const bool left = text.containsIgnoreCase("l");
    return 0.5 + 0.005 * (left ? -std::abs(*number) : *number);
}

std::optional<double> percentFromText(const juce::String& text) {
    const auto number = parseNumber(text.toStdString());
    return number ? std::optional(*number / 100.0) : std::nullopt;
}

/// True if paint() of the content draws the same picture. The controls repaint themselves.
bool looksEqual(const TrackView& a, const TrackView& b) {
    return a.slot == b.slot && a.title == b.title && a.state == b.state && a.failed == b.failed &&
           a.working == b.working;
}

const char* generateTooltip(GenerateAction action) {
    switch (action) {
    case GenerateAction::connectModel:
        return "Opens the model settings. Paste track and Presets work without a model.";
    case GenerateAction::generate:
    case GenerateAction::generateAgain:
        return "The model writes a new version from the prompt (Command and Return in the prompt field). The "
               "other versions stay in the list.";
    case GenerateAction::adapt:
    case GenerateAction::adaptAgain:
        return "The model changes the sound that plays now, as the prompt tells (Command and Return in the "
               "prompt field). The result is a new version.";
    }
    return "";
}

} // namespace

// --- banner ---

void SidePanel::Banner::setMessage(const juce::String& message, bool isError) {
    const juce::String lead = isError ? "Error. " : "Note. ";
    if (message == text() && lead == lead_)
        return;
    lead_ = lead;
    setText(message, message.isEmpty() ? juce::String() : lead);
    setBox(isError ? Box::error : Box::info);
    setVisible(message.isNotEmpty());
    announce();
}

// --- content ---

SidePanel::Content::Content(TrackActions& actions) : actions_(actions), stepPage_(actions) {
    addAndMakeVisible(trackPage_);
    trackPage_.setInterceptsMouseClicks(false, true);
    addChildComponent(stepPage_);
    addChildComponent(banner_);
    trackPage_.addAndMakeVisible(prompt_);
    for (auto* button : {&generate_, &cancel_, &paste_, &copy_, &presets_, &copyCode_})
        trackPage_.addAndMakeVisible(button);
    trackPage_.addAndMakeVisible(knobPages_);
    knobPages_.onPage = [this](KnobPage page) { actions_.selectKnobPage(view_.id, page); };
    knobPages_.onFocusLost = [this] {
        if (view_.hasPart)
            knobs_.front()->grabKeyboardFocus();
        else
            prompt_.focusField(); // the knobs are disabled
    };
    for (auto& knob : knobs_) {
        knob = std::make_unique<KnobControl>(KnobControl::Size::large);
        trackPage_.addAndMakeVisible(*knob);
    }
    addSection(volumeLabel_, "Volume");
    trackPage_.addAndMakeVisible(volume_);
    addSection(panLabel_, "Pan");
    trackPage_.addAndMakeVisible(pan_);
    addSection(codeLabel_, "Code (read-only)");
    addSection(levelLabel_, "Level");
    addSection(versionsLabel_, "Versions");
    levelLabel_.setJustificationType(juce::Justification::centredRight);

    code_.setMultiLine(true, true);
    code_.setReadOnly(true);
    code_.setCaretVisible(false);
    code_.setTabKeyUsedAsCharacter(false);
    code_.setFont(theme::mono(theme::typeSmall));
    code_.setColour(juce::TextEditor::textColourId, theme::code);
    code_.setTitle("Code of the track, read-only");
    code_.setScrollBarThickness(theme::scrollBarWidth);
    trackPage_.addAndMakeVisible(code_);
    trackPage_.addAndMakeVisible(meter_);
    trackPage_.addAndMakeVisible(versions_);

    generate_.setColour(juce::TextButton::buttonColourId, theme::accent);
    generate_.setColour(juce::TextButton::textColourOffId, theme::onLight);
    paste_.setTooltip("Reads a track in the JSON format from the clipboard and checks it before it plays.");
    copy_.setTooltip("Puts this track on the clipboard in the JSON format.");
    presets_.setTooltip("Saves this track as a preset, or loads a preset or an example.");
    cancel_.setTooltip("Stops the work. The version that plays does not change.");
    connectPrompt();
    connectButtons();
    for (int i = 0; i < kKnobsPerPage; ++i)
        connectKnob(i);
    connectMixFader(volume_, Param::volume);
    connectMixFader(pan_, Param::pan);
}

/// The user can close the window directly after a movement of the audio clip (F5).
SidePanel::Content::~Content() {
    prompt_.sendAudioStart();
}

void SidePanel::Content::addSection(juce::Label& label, const juce::String& text) {
    makeSectionTitle(label, text);
    trackPage_.addAndMakeVisible(label);
}

void SidePanel::Content::connectPrompt() {
    prompt_.onPromptChange = [this](const juce::String& text) {
        if (hasTrack_)
            actions_.setPrompt(view_.id, text);
    };
    prompt_.onMatchHarmonyChange = [this](bool isOn) {
        if (hasTrack_)
            actions_.setMatchHarmony(view_.id, isOn);
    };
    prompt_.onAdaptChange = [this](bool isOn) {
        if (hasTrack_)
            actions_.setAdapt(view_.id, isOn);
    };
    prompt_.onKeepCompositionChange = [this](bool isOn) {
        if (hasTrack_)
            actions_.setKeepComposition(view_.id, isOn);
    };
    prompt_.onLoadAudio = [this] {
        if (hasTrack_)
            actions_.loadAudio(view_.id);
    };
    prompt_.onAudioModeChange = [this](AudioMode mode) { actions_.setAudioMode(view_.id, mode); };
    prompt_.onAudioStartChange = [this](double seconds) { actions_.setAudioStart(view_, seconds); };
    prompt_.onRemoveAudio = [this] { actions_.removeAudio(view_.id); };
    prompt_.onHeightChange = [this] {
        if (onHeightChange)
            onHeightChange();
    };
    prompt_.onGenerate = [this] { generate(); };
    actions_.onBeforeGenerate = [this] {
        prompt_.sendText();
        prompt_.sendAudioStart();
    };
}

void SidePanel::Content::connectButtons() {
    generate_.onClick = [this] { generate(); };
    cancel_.onClick = [this] { actions_.cancel(view_.id); };
    paste_.onClick = [this] { actions_.pasteFromClipboard(view_.id); };
    copy_.onClick = [this] { actions_.copyToClipboard(view_.id); };
    presets_.onClick = [this] { actions_.showPresetMenu(view_.id, presets_); };
    copyCode_.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(code_.getText()); };
    versions_.onSelect = [this](int number) { actions_.selectVersion(view_.id, number); };
}

/// While the track works, Cancel is in the place of the button, and the keyboard must do the same.
void SidePanel::Content::generate() {
    if (hasTrack_ && !view_.working)
        actions_.generate(view_.id);
}

void SidePanel::Content::showGenerate() {
    generate_.setButtonText(name(view_.generateAction));
    generate_.setTooltip(generateTooltip(view_.generateAction));
    generate_.setEnabled(hasTrack_);
    auto& shown = view_.working ? cancel_ : generate_;
    auto& hidden = view_.working ? generate_ : cancel_;
    const bool hadFocus = hidden.hasKeyboardFocus(false);
    shown.setVisible(true);
    if (hadFocus)
        shown.grabKeyboardFocus();
    hidden.setVisible(false);
}

void SidePanel::Content::connectKnob(int index) {
    auto& knob = *knobs_[static_cast<std::size_t>(index)];
    actions_.connectGesture(knob, view_,
                            [this, index] { return TrackActions::knobParam(firstKnob_ + index); });
    knob.onChange = [this, index](double position) {
        actions_.setKnob(view_, firstKnob_ + index, position);
    };
    knob.onReset = [this, index] { actions_.resetKnob(view_, firstKnob_ + index); };
    knob.onLockChange = [this, index](bool locked) {
        actions_.setKnobLocked(view_, firstKnob_ + index, locked);
    };
}

void SidePanel::Content::showKnobs() {
    const auto page = actions_.knobPage(view_.id);
    const auto trackName = "track " + juce::String(view_.number());
    const auto context = view_.hasKnobPages() ? nameOf(page) + ", " + trackName : trackName;
    firstKnob_ = firstKnobOf(view_.knobs, page);
    for (std::size_t i = 0; i < knobs_.size(); ++i) {
        const auto knob = static_cast<std::size_t>(firstKnob_) + i;
        knobs_[i]->setAccentColour(theme::slotColour(view_.slot));
        if (view_.hasPart)
            knobs_[i]->setKnob(view_.knobs[knob], context, view_.stepsWithValue[knob]);
        else
            knobs_[i]->setNoKnob();
    }
}

void SidePanel::Content::showKnobPages() {
    knobPages_.setAccentColour(theme::slotColour(view_.slot));
    if (view_.hasKnobPages())
        knobPages_.showPages(actions_.knobPage(view_.id), view_.knobPages,
                             "track " + juce::String(view_.number()));
    else
        knobPages_.showNoPages(view_.hasPart);
}

void SidePanel::Content::showKnobPage(std::uint64_t trackId) {
    if (!hasTrack_ || trackId != view_.id)
        return;
    for (auto& knob : knobs_)
        knob->cancelInteraction(); // with the old knob
    showKnobs();
    showKnobPages();
    stepPage_.showKnobPage();
}

bool SidePanel::Content::useKnobPageKey(KnobPage page) {
    const bool isStep = stepPage_.isVisible();
    auto& buttons = knobPagesOf(isStep);
    const bool isOnButton = buttons.focusedPage().has_value();
    bool isOnKnob = false;
    for (std::size_t i = 0; i < knobs_.size(); ++i)
        isOnKnob |= knobOf(isStep, i).hasKeyboardFocus(true);
    if (!isOnButton && !isOnKnob)
        return false;
    if (view_.hasKnobPages())
        actions_.selectKnobPage(view_.id, page);
    if (isOnButton)
        buttons.focusPage(page);
    return true;
}

void SidePanel::Content::connectMixFader(Fader& fader, Param kind) {
    const bool isPan = kind == Param::pan;
    const auto apply = [this, isPan](double position) {
        if (isPan)
            actions_.setPan(view_.id, position * 2.0 - 1.0);
        else
            actions_.setVolume(view_.id, position);
    };
    actions_.connectGesture(fader, view_, kind);
    fader.setWheelNeedsFocus(true);
    fader.onChange = apply;
    fader.onReset = [apply, isPan] { apply(isPan ? 0.5 : Track{}.volume); };
    fader.positionForText = isPan ? panFromText : percentFromText;
    if (isPan)
        fader.textForPosition = panText;
}

void SidePanel::Content::cancelInteraction() {
    for (auto& knob : knobs_)
        knob->cancelInteraction();
    for (auto* fader : {&volume_, &pan_})
        fader->cancelInteraction();
    prompt_.endInteraction();
}

/// The keyboard focus goes to the same knob or the same button of a knob page, or else to the first knob.
void SidePanel::Content::showPage(bool showsStep) {
    if (stepPage_.isVisible() == showsStep)
        return;
    cancelInteraction();
    stepPage_.cancelInteraction();
    juce::Component& shown = showsStep ? static_cast<juce::Component&>(stepPage_) : trackPage_;
    juce::Component& hidden = showsStep ? trackPage_ : static_cast<juce::Component&>(stepPage_);
    shown.setVisible(true);
    if (hidden.hasKeyboardFocus(true)) {
        std::size_t next = 0;
        for (std::size_t i = 0; i < knobs_.size(); ++i)
            if (knobOf(!showsStep, i).hasKeyboardFocus(true))
                next = i;
        const auto page = knobPagesOf(!showsStep).focusedPage();
        if (page && view_.hasKnobPages())
            knobPagesOf(showsStep).focusPage(*page);
        else
            knobOf(showsStep, next).grabKeyboardFocus();
    }
    hidden.setVisible(false);
    repaint();
}

void SidePanel::Content::setView(const SessionView& session) {
    const auto* track = session.find(actions_.selected());
    const auto next = track != nullptr ? *track : TrackView{};
    if (!next.isSameTrack(view_))
        cancelInteraction();
    if (!next.isSameVersion(view_))
        for (auto& knob : knobs_)
            knob->cancelInteraction();
    const auto before = std::exchange(view_, next);
    const bool hadTrack = std::exchange(hasTrack_, track != nullptr);
    if (!hasTrack_) {
        view_.title = "No track";
        view_.generateAction = session.hasModel ? GenerateAction::generate : GenerateAction::connectModel;
    }
    if (hadTrack != hasTrack_ || !looksEqual(before, view_))
        repaint();
    const auto colour = theme::slotColour(view_.slot);
    const auto trackName = "track " + juce::String(view_.number());

    banner_.setMessage(view_.message, view_.failed);
    prompt_.setEnabled(hasTrack_);
    prompt_.setPrompt(view_.sessionNumber, view_.id, view_.prompt);
    prompt_.setTrackName(trackName);
    prompt_.setMatchHarmony(view_.matchHarmony);
    prompt_.setAdapt(view_);
    prompt_.setAudio(view_);
    showGenerate();
    paste_.setEnabled(hasTrack_);
    presets_.setEnabled(hasTrack_);
    copy_.setEnabled(view_.hasPart);
    copyCode_.setEnabled(view_.hasPart);
    showKnobs();
    showKnobPages();
    for (auto* fader : {&volume_, &pan_}) {
        fader->setEnabled(hasTrack_);
        fader->setAccentColour(colour);
    }
    volume_.setPosition(view_.volume);
    volume_.setTitle("Volume of " + trackName);
    pan_.setPosition((view_.pan + 1.0) * 0.5);
    pan_.setTitle("Pan of " + trackName);
    const auto shownCode = view_.hasPart ? session.code : juce::String("; This track has no code.");
    if (code_.getText() != shownCode)
        code_.setText(shownCode, juce::dontSendNotification);
    meter_.setAccentColour(colour);
    meter_.setTitle("Level of " + trackName);
    versions_.setVersions(session.versions, colour);
    versionsLabel_.setText(session.versions.empty() ? "Versions: none" : "Versions",
                           juce::dontSendNotification);
    const int step = actions_.selectedStep();
    const bool showsStep = step >= 0 && step < static_cast<int>(session.sequencer.steps.size());
    if (showsStep)
        stepPage_.setView(session.sequencer, view_.knobs, step);
    showPage(showsStep);
}

void SidePanel::Content::addPeak(float peak) {
    meter_.addPeak(peak);
    levelLabel_.setText(meter_.levelText(), juce::dontSendNotification);
}

void SidePanel::Content::layout(int width, int availableHeight) {
    const int bannerHeight = banner_.heightFor(width);
    const int promptHeight = prompt_.preferredHeight(width, availableHeight < kUsualHeight);
    const int versionHeight = versions_.preferredHeight();
    const int knobsBottom =
        theme::controlHeight + theme::spaceM + (bannerHeight > 0 ? bannerHeight + theme::spaceM : 0) +
        promptHeight + theme::spaceM + 2 * (theme::controlHeight + theme::spaceS) +
        theme::spaceS + kKnobPagesHeight + theme::spaceS + kKnobHeight;
    const int fixedHeight =
        knobsBottom + theme::spaceM +
        2 * (theme::smallControlHeight + theme::spaceS) + theme::spaceM + theme::smallControlHeight +
        theme::spaceS + theme::spaceM + theme::labelHeight + theme::spaceS + versionHeight;
    const int codeHeight = juce::jmax(kMinimumCodeHeight, availableHeight - fixedHeight);
    const int stepHeight = knobsBottom + StepPage::kSettingsHeight;
    setSize(width, stepPage_.isVisible() ? stepHeight : fixedHeight + codeHeight);
    trackPage_.setSize(width, fixedHeight + codeHeight);
    stepPage_.setSize(width, stepHeight);

    StepPage::Places step;
    auto area = trackPage_.getLocalBounds();
    step.title = area.withHeight(theme::controlHeight);
    auto header = area.removeFromTop(theme::controlHeight);
    numberArea_ = header.removeFromLeft(theme::controlHeight);
    header.removeFromLeft(theme::spaceS);
    stateArea_ = header.removeFromRight(juce::jmin(120, header.getWidth() / 2));
    titleArea_ = header;
    area.removeFromTop(theme::spaceM);
    if (bannerHeight > 0) {
        banner_.setBounds(area.removeFromTop(bannerHeight));
        area.removeFromTop(theme::spaceM);
    }
    step.notes = area;
    prompt_.setBounds(area.removeFromTop(promptHeight));
    area.removeFromTop(theme::spaceM);

    const auto work = area.removeFromTop(theme::controlHeight);
    generate_.setBounds(work);
    cancel_.setBounds(work);
    area.removeFromTop(theme::spaceS);
    auto row = area.removeFromTop(theme::controlHeight);
    const int buttonWidth = (row.getWidth() - 2 * theme::spaceS) / 3;
    paste_.setBounds(row.removeFromLeft(buttonWidth));
    row.removeFromLeft(theme::spaceS);
    copy_.setBounds(row.removeFromLeft(buttonWidth));
    row.removeFromLeft(theme::spaceS);
    presets_.setBounds(row);
    area.removeFromTop(2 * theme::spaceS);

    step.knobPages = area.removeFromTop(kKnobPagesHeight);
    knobPages_.setBounds(step.knobPages);
    step.soundTitle = step.knobPages.withHeight(theme::smallControlHeight)
                          .withBottomY(step.knobPages.getY() - theme::spaceS);
    step.notes.setBottom(step.soundTitle.getY() - theme::spaceM);
    area.removeFromTop(theme::spaceS);
    step.knobs = area.removeFromTop(kKnobHeight);
    for (int i = 0; i < kKnobsPerPage; ++i)
        knobs_[static_cast<std::size_t>(i)]->setBounds(knobArea(step.knobs, i));
    stepPage_.setPlaces(step);
    area.removeFromTop(theme::spaceM);
    auto volumeRow = area.removeFromTop(theme::smallControlHeight);
    volumeLabel_.setBounds(volumeRow.removeFromLeft(kMixLabelWidth));
    volume_.setBounds(volumeRow);
    area.removeFromTop(theme::spaceS);
    auto panRow = area.removeFromTop(theme::smallControlHeight);
    panLabel_.setBounds(panRow.removeFromLeft(kMixLabelWidth));
    pan_.setBounds(panRow);
    area.removeFromTop(theme::spaceS + theme::spaceM);

    auto codeHeader = area.removeFromTop(theme::smallControlHeight);
    levelLabel_.setBounds(codeHeader.removeFromRight(62));
    copyCode_.setBounds(codeHeader.removeFromRight(76));
    codeLabel_.setBounds(codeHeader);
    area.removeFromTop(theme::spaceS);
    auto codeRow = area.removeFromTop(codeHeight);
    meter_.setBounds(codeRow.removeFromRight(kMeterWidth));
    codeRow.removeFromRight(theme::spaceS);
    code_.setBounds(codeRow);
    area.removeFromTop(theme::spaceM);
    versionsLabel_.setBounds(area.removeFromTop(theme::labelHeight));
    area.removeFromTop(theme::spaceS);
    versions_.setBounds(area);
}

void SidePanel::Content::paint(juce::Graphics& g) {
    if (stepPage_.isVisible())
        return; // it has its own title
    if (hasTrack_) {
        const auto circle = numberArea_.toFloat().withSizeKeepingCentre(24.0f, 24.0f);
        g.setColour(theme::slotColour(view_.slot));
        g.fillEllipse(circle);
        g.setColour(theme::onLight);
        g.setFont(theme::font(theme::typeBody, true));
        g.drawText(juce::String(view_.number()), circle, juce::Justification::centred, false);
    }
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeHeading, true));
    g.drawText(view_.title, titleArea_, juce::Justification::centredLeft, true);
    g.setColour(view_.failed ? theme::bad : view_.working ? theme::busy : theme::dim);
    g.setFont(theme::mono(theme::typeSmall, true));
    g.drawFittedText(view_.state, stateArea_, juce::Justification::centredRight, 1, 0.85f);
}

juce::String SidePanel::Content::getTooltip() {
    return titleArea_.contains(getMouseXYRelative()) ? titleTooltip(view_) : juce::String();
}

// --- panel ---

SidePanel::SidePanel(TrackActions& actions) : content_(actions) {
    setTitle("Selected track");
    setFocusContainerType(FocusContainerType::focusContainer);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(theme::scrollBarWidth);
    viewport_.setWantsKeyboardFocus(false); // it has no name and shows no focus
    addAndMakeVisible(viewport_);
    content_.onHeightChange = [this] { resized(); };
}

void SidePanel::showKnobPage(std::uint64_t trackId) {
    content_.showKnobPage(trackId);
}

void SidePanel::setView(const SessionView& view) {
    content_.setView(view);
    resized();
}

/// The Tab key can go to a control that is not in the visible part of the panel.
void SidePanel::focusOfChildComponentChanged(FocusChangeType cause) {
    if (cause == focusChangedByTabKey)
        scrollToFocus();
}

bool SidePanel::keyPressed(const juce::KeyPress& key) {
    if (const auto page = knobPageOfKey(key))
        return content_.useKnobPageKey(*page);
    // JUCE does not tell the panel when the focus moves between two of its controls, so the panel moves it.
    auto* focused = getCurrentlyFocusedComponent();
    if (!key.isKeyCode(juce::KeyPress::tabKey) || focused == nullptr)
        return false;
    focused->moveKeyboardFocusToSibling(!key.getModifiers().isShiftDown());
    if (hasKeyboardFocus(true))
        scrollToFocus();
    return true;
}

void SidePanel::addPeak(float peak) {
    content_.addPeak(peak);
}

void SidePanel::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(area, theme::radiusL);
    g.setColour(theme::line);
    g.drawRoundedRectangle(area, theme::radiusL, 1.0f);
}

void SidePanel::resized() {
    const auto area = getLocalBounds().reduced(theme::spaceL - 2);
    viewport_.setBounds(area.withTrimmedRight(-theme::scrollBarWidth));
    content_.layout(area.getWidth() - theme::spaceS, area.getHeight());
}

} // namespace octet
