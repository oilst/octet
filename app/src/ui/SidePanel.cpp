#include "ui/SidePanel.h"
#include "plugin/KnobText.h"
#include "ui/Theme.h"

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr int kKnobHeight = 112;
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

} // namespace

// --- banner ---

void SidePanel::Banner::setMessage(const juce::String& message, bool isError) {
    if (message == message_ && isError == isError_)
        return;
    message_ = message;
    isError_ = isError;
    setVisible(message.isNotEmpty());
    setTitle((isError ? "Error: " : "Information: ") + message);
    repaint();
    if (auto* handler = getAccessibilityHandler(); handler != nullptr && message.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement(
            message, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::TextLayout SidePanel::Banner::makeLayout(float width) const {
    juce::AttributedString text;
    text.setWordWrap(juce::AttributedString::byWord);
    text.append((isError_ ? "Error. " : "Note. "), theme::font(theme::typeSmall, true), theme::text);
    text.append(message_, theme::font(theme::typeSmall), theme::text);
    juce::TextLayout layout;
    layout.createLayout(text, width);
    return layout;
}

int SidePanel::Banner::heightFor(int width) const {
    if (message_.isEmpty())
        return 0;
    const auto layout = makeLayout(static_cast<float>(width - 2 * theme::spaceM));
    return juce::roundToInt(std::ceil(layout.getHeight())) + 2 * theme::spaceS + 2;
}

void SidePanel::Banner::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(isError_ ? theme::errorFill : theme::infoFill);
    g.fillRoundedRectangle(area, theme::radiusM);
    g.setColour(isError_ ? theme::errorLine : theme::infoLine);
    g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
    const auto text = area.reduced(static_cast<float>(theme::spaceM), static_cast<float>(theme::spaceS));
    makeLayout(text.getWidth()).draw(g, text);
}

// --- content ---

SidePanel::Content::Content(TrackActions& actions) : actions_(actions) {
    addChildComponent(banner_);
    addAndMakeVisible(prompt_);
    for (auto* button : {&generate_, &cancel_, &paste_, &copy_, &examples_, &copyCode_})
        addAndMakeVisible(button);
    addSection(soundLabel_, "Sound");
    for (auto& knob : knobs_) {
        knob = std::make_unique<KnobControl>(KnobControl::Size::large);
        addAndMakeVisible(*knob);
    }
    addSection(volumeLabel_, "Volume");
    addAndMakeVisible(volume_);
    addSection(panLabel_, "Pan");
    addAndMakeVisible(pan_);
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
    addAndMakeVisible(code_);
    addAndMakeVisible(meter_);
    addAndMakeVisible(versions_);

    generate_.setEnabled(false);
    generate_.setTooltip("Model access is not in this version. Use Paste track or Examples to get a part.");
    paste_.setTooltip("Reads a track in the JSON format from the clipboard and checks it before it plays.");
    copy_.setTooltip("Puts this track on the clipboard in the JSON format.");
    examples_.setTooltip("Loads an example of the backend into this track.");
    cancel_.setTooltip("Stops the work. The version that plays does not change.");
    connectButtons();
    for (int i = 0; i < kKnobCount; ++i)
        connectKnob(i);
    connectMixFader(volume_, Param::volume);
    connectMixFader(pan_, Param::pan);
}

void SidePanel::Content::addSection(juce::Label& label, const juce::String& text) {
    label.setText(text, juce::dontSendNotification);
    label.setFont(theme::font(theme::typeSmall, true));
    label.setColour(juce::Label::textColourId, theme::dim);
    label.setBorderSize({});
    addAndMakeVisible(label);
}

void SidePanel::Content::connectButtons() {
    prompt_.onPromptChange = [this](const juce::String& text) {
        if (hasTrack_)
            actions_.setPrompt(view_.id, text);
    };
    cancel_.onClick = [this] { actions_.cancel(view_.id); };
    paste_.onClick = [this] { actions_.pasteFromClipboard(view_.id); };
    copy_.onClick = [this] { actions_.copyToClipboard(view_.id); };
    examples_.onClick = [this] { actions_.showExampleMenu(view_.id, examples_); };
    copyCode_.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(code_.getText()); };
    versions_.onSelect = [this](int index) { actions_.selectVersion(view_.id, index); };
}

void SidePanel::Content::connectKnob(int index) {
    auto& knob = *knobs_[static_cast<std::size_t>(index)];
    actions_.connectGesture(knob, view_, TrackActions::knobParam(index));
    knob.onChange = [this, index](double position) { actions_.setKnob(view_.id, index, position); };
    knob.onReset = [this, index] { actions_.resetKnob(view_.id, index); };
    knob.onLockChange = [this, index](bool locked) { actions_.setKnobLocked(view_.id, index, locked); };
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

void SidePanel::Content::setView(const TrackView* track, const std::vector<VersionView>& versions,
                                 const juce::String& code) {
    const auto next = track != nullptr ? *track : TrackView{};
    if (!next.isSameTrack(view_)) {
        for (auto& knob : knobs_)
            knob->cancelInteraction();
        for (auto* fader : {&volume_, &pan_})
            fader->cancelInteraction();
    }
    hasTrack_ = track != nullptr;
    view_ = next;
    if (!hasTrack_)
        view_.title = "No track";
    const auto colour = theme::slotColour(view_.slot);
    const auto trackName = "track " + juce::String(view_.number());

    banner_.setMessage(view_.message, view_.failed);
    prompt_.setEnabled(hasTrack_);
    prompt_.setPrompt(view_.id, view_.prompt);
    prompt_.setTrackName(trackName);
    generate_.setVisible(!view_.working);
    cancel_.setVisible(view_.working);
    paste_.setEnabled(hasTrack_);
    examples_.setEnabled(hasTrack_);
    copy_.setEnabled(view_.hasPart);
    copyCode_.setEnabled(view_.hasPart);
    for (std::size_t i = 0; i < knobs_.size(); ++i) {
        knobs_[i]->setAccentColour(colour);
        if (view_.hasPart)
            knobs_[i]->setKnob(view_.knobs[i], trackName);
        else
            knobs_[i]->setNoKnob();
    }
    for (auto* fader : {&volume_, &pan_}) {
        fader->setEnabled(hasTrack_);
        fader->setAccentColour(colour);
    }
    volume_.setPosition(view_.volume);
    volume_.setTitle("Volume of " + trackName);
    pan_.setPosition((view_.pan + 1.0) * 0.5);
    pan_.setTitle("Pan of " + trackName);
    const auto shownCode = view_.hasPart ? code : juce::String("; This track has no code.");
    if (code_.getText() != shownCode)
        code_.setText(shownCode, juce::dontSendNotification);
    meter_.setAccentColour(colour);
    meter_.setTitle("Level of " + trackName);
    versions_.setVersions(versions, colour);
    versionsLabel_.setText(versions.empty() ? "Versions: none" : "Versions", juce::dontSendNotification);
    repaint();
}

void SidePanel::Content::addPeak(float peak) {
    meter_.addPeak(peak);
    levelLabel_.setText(meter_.levelText(), juce::dontSendNotification);
}

void SidePanel::Content::layout(int width, int availableHeight) {
    const int bannerHeight = banner_.heightFor(width);
    const int versionHeight = versions_.preferredHeight();
    const int fixedHeight =
        theme::controlHeight + theme::spaceM + (bannerHeight > 0 ? bannerHeight + theme::spaceM : 0) +
        PromptSection::kMinimumHeight + theme::spaceM + 2 * (theme::controlHeight + theme::spaceS) +
        theme::spaceS + theme::labelHeight + theme::spaceXs + kKnobHeight + theme::spaceM +
        2 * (theme::smallControlHeight + theme::spaceS) + theme::spaceM + theme::smallControlHeight +
        theme::spaceS + theme::spaceM + theme::labelHeight + theme::spaceS + versionHeight;
    const int codeHeight = juce::jmax(kMinimumCodeHeight, availableHeight - fixedHeight);
    setSize(width, fixedHeight + codeHeight);

    auto area = getLocalBounds();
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
    prompt_.setBounds(area.removeFromTop(PromptSection::kMinimumHeight));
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
    examples_.setBounds(row);
    area.removeFromTop(2 * theme::spaceS);

    soundLabel_.setBounds(area.removeFromTop(theme::labelHeight));
    area.removeFromTop(theme::spaceXs);
    const auto knobRow = area.removeFromTop(kKnobHeight);
    for (int i = 0; i < kKnobCount; ++i)
        knobs_[static_cast<std::size_t>(i)]->setBounds(knobRow.getX() + i * knobRow.getWidth() / kKnobCount,
                                                       knobRow.getY(), knobRow.getWidth() / kKnobCount,
                                                       kKnobHeight);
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
    g.drawText(view_.state, stateArea_, juce::Justification::centredRight, true);
}

// --- panel ---

SidePanel::SidePanel(TrackActions& actions) : actions_(actions), content_(actions) {
    setTitle("Selected track");
    setFocusContainerType(FocusContainerType::focusContainer);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(theme::scrollBarWidth);
    addAndMakeVisible(viewport_);
}

void SidePanel::setView(const SessionView& view) {
    content_.setView(view.find(actions_.selected()), view.versions, view.code);
    resized();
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
