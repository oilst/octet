#include "ui/ExplanationSection.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <utility>

namespace octet {
namespace {

using Paragraph = ExplanationParagraph;
using Kind = Paragraph::Kind;

constexpr int kRegisterButtons = 1; // the number of the radio group
constexpr int kExplanationWidth = 82;
constexpr int kCodeWidth = 46;
constexpr int kCopyWidth = 46;
constexpr int kLevelWidth = 62;
constexpr int kMeterWidth = 12;

juce::Colour colourOf(Kind kind) {
    switch (kind) {
    case Kind::modules:
        return theme::dim;
    case Kind::work:
        return theme::busy;
    case Kind::warning:
        return theme::warning;
    case Kind::error:
        return theme::bad;
    case Kind::text:
    case Kind::heading:
        break;
    }
    return theme::text;
}

juce::String workText(const ExplanationView& view) {
    const auto version = view.otherVersion > 0 ? " of version " + juce::String(view.otherVersion) : "";
    return "The model writes the explanation" + version + ". The track continues to play.";
}

juce::String errorText(const ExplanationView& view) {
    return "Error. " + view.problem;
}

/// A paragraph starts after an empty line, but directly below its heading.
juce::String gapBefore(const std::vector<Paragraph>& paragraphs, std::size_t index) {
    if (index == 0)
        return {};
    return paragraphs[index - 1].kind == Kind::heading ? "\n" : "\n\n";
}

void show(juce::TextEditor& editor, const std::vector<Paragraph>& paragraphs) {
    editor.clear();
    for (std::size_t i = 0; i < paragraphs.size(); ++i) {
        const auto& [kind, text] = paragraphs[i];
        editor.setFont(theme::font(theme::typeBody, kind == Kind::heading));
        editor.setColour(juce::TextEditor::textColourId, colourOf(kind));
        editor.insertTextAtCaret(gapBefore(paragraphs, i) + text);
    }
}

const char* tooltipOf(ExplainAction action) {
    if (action == ExplainAction::connectModel)
        return "Opens the model settings.";
    return "The model explains the version that plays now. The sound does not change.";
}

/// The button "Generate" can have the same text, so a screen reader needs more words.
juce::String titleOf(ExplainAction action) {
    switch (action) {
    case ExplainAction::connectModel:
        return "Connect a model for the explanation";
    case ExplainAction::tryAgain:
        return "Try again to explain sound design and composition";
    case ExplainAction::explain:
    case ExplainAction::explainAgain:
        break;
    }
    return name(action);
}

} // namespace

std::vector<Paragraph> explanationParagraphs(const ExplanationView& view) {
    std::vector<Paragraph> paragraphs;
    if (view.canExplain())
        paragraphs.push_back({Kind::modules, view.modules});
    if (view.isWorking)
        paragraphs.push_back({Kind::work, workText(view)});
    else if (!view.hasPart)
        paragraphs.push_back({Kind::text, "This track has no sound yet."});
    else if (!view.canExplain())
        paragraphs.push_back({Kind::text, "GrooveLM cannot play this version, so the model cannot explain "
                                          "it."});
    if (view.problem.isNotEmpty())
        paragraphs.push_back({Kind::error, errorText(view)});
    if (view.hasText()) {
        if (view.isOutdated)
            paragraphs.push_back({Kind::warning, "You changed the track after this explanation."});
        paragraphs.push_back({Kind::heading, "Sound design"});
        paragraphs.push_back({Kind::text, view.soundDesign});
        paragraphs.push_back({Kind::heading, "Composition"});
        paragraphs.push_back({Kind::text, view.composition});
    } else if (view.canExplain() && !view.isWorking && view.problem.isEmpty()) {
        paragraphs.push_back({Kind::text, "The model can explain how this sound is made and why the "
                                          "composition works."});
    }
    return paragraphs;
}

ExplanationSection::ExplanationSection() {
    for (auto* button : {&explanationRegister_, &codeRegister_}) {
        button->setRadioGroupId(kRegisterButtons, juce::dontSendNotification);
        button->onClick = [this, isCode = button == &codeRegister_] {
            showRegister(isCode);
            onRegister(isCode);
        };
        addAndMakeVisible(button);
    }
    explanationRegister_.setTitle("Explanation of the track");
    codeRegister_.setTitle("Code of the track");
    copy_.setTooltip("Copies the text of the open register.");
    copy_.onClick = [this] { onCopy(text_.getText()); };
    addAndMakeVisible(copy_);
    makeSectionTitle(levelLabel_, "Level");
    levelLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(levelLabel_);
    addAndMakeVisible(text_);
    addAndMakeVisible(meter_);
    action_.onClick = [this] { onExplain(); };
    addChildComponent(action_);
    cancel_.setTitle("Cancel the explanation");
    cancel_.setTooltip("Stops the explanation. The track does not change.");
    cancel_.onClick = [this] { onCancel(); };
    addChildComponent(cancel_);
    showRegister(false);
}

void ExplanationSection::showRegister(bool isCode) {
    isCode_ = isCode;
    explanationRegister_.setToggleState(!isCode, juce::dontSendNotification);
    codeRegister_.setToggleState(isCode, juce::dontSendNotification);
    text_.setTitle(juce::String(isCode ? "Code" : "Explanation") + " of the track, read-only");
    showText();
    showAction();
    resized();
}

void ExplanationSection::setView(const TrackView& track, const ExplanationView& explanation,
                                 const juce::String& code) {
    announceResult(track, explanation);
    track_ = track;
    explanation_ = explanation;
    code_ = code.isEmpty() ? juce::String("; This track has no code.") : code;
    copy_.setEnabled(track.hasPart);
    meter_.setAccentColour(theme::slotColour(track.slot));
    meter_.setTitle("Level of track " + juce::String(track.number()));
    showText();
    showAction();
}

/// The place of the reader stays if the text is the same.
void ExplanationSection::showText() {
    const auto next = isCode_ ? std::vector<Paragraph>() : explanationParagraphs(explanation_);
    if (std::exchange(shown_, next) == next && (!isCode_ || text_.getText() == code_))
        return;
    if (isCode_) {
        text_.setFont(theme::mono(theme::typeSmall));
        text_.setColour(juce::TextEditor::textColourId, theme::code);
        text_.setText(code_, juce::dontSendNotification);
    } else {
        show(text_, shown_);
    }
    text_.setCaretPosition(0);
    // JUCE scrolls only until the caret shows, and the margin above it stays hidden. The first line cannot
    // go to the middle, so this shows the margin also.
    text_.scrollEditorToPositionCaret(0, text_.getHeight() / 2);
}

/// Cancel is in the place of the button during the work, and it takes its keyboard focus.
void ExplanationSection::showAction() {
    action_.setButtonText(name(explanation_.action));
    action_.setTitle(titleOf(explanation_.action));
    action_.setTooltip(tooltipOf(explanation_.action));
    action_.setEnabled(explanation_.canExplain());
    auto& shown = explanation_.isWorking ? cancel_ : action_;
    auto& hidden = explanation_.isWorking ? action_ : cancel_;
    const bool hadFocus = hidden.hasKeyboardFocus(false);
    shown.setVisible(!isCode_);
    if (hadFocus)
        shown.grabKeyboardFocus();
    hidden.setVisible(false);
}

void ExplanationSection::announceResult(const TrackView& next, const ExplanationView& nextExplanation) {
    if (!next.isSameVersion(track_) || !explanation_.isWorking || nextExplanation.isWorking || !onAnnounce)
        return;
    if (nextExplanation.problem.isNotEmpty())
        onAnnounce(errorText(nextExplanation));
    else if (nextExplanation.soundDesign != explanation_.soundDesign ||
             nextExplanation.composition != explanation_.composition)
        onAnnounce("The explanation is ready.");
}

void ExplanationSection::addPeak(float peak) {
    meter_.addPeak(peak);
    levelLabel_.setText(meter_.levelText(), juce::dontSendNotification);
}

void ExplanationSection::resized() {
    auto area = getLocalBounds();
    auto header = area.removeFromTop(theme::smallControlHeight);
    levelLabel_.setBounds(header.removeFromRight(kLevelWidth));
    explanationRegister_.setBounds(header.removeFromLeft(kExplanationWidth));
    header.removeFromLeft(theme::spaceS);
    codeRegister_.setBounds(header.removeFromLeft(kCodeWidth));
    copy_.setBounds(header.removeFromRight(kCopyWidth));
    area.removeFromTop(theme::spaceS);
    if (!isCode_) {
        const auto row = area.removeFromTop(theme::controlHeight);
        action_.setBounds(row);
        cancel_.setBounds(row);
        area.removeFromTop(theme::spaceS);
    }
    meter_.setBounds(area.removeFromRight(kMeterWidth));
    area.removeFromRight(theme::spaceS);
    text_.setBounds(area);
}

} // namespace octet
