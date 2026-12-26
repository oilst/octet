// The part of the side panel with the registers "Explanation" and "Code" of the selected track (F12), and
// with the level of the track.
#pragma once
#include "ui/LevelMeter.h"
#include "ui/ReadOnlyText.h"
#include "ui/TrackView.h"
#include <functional>
#include <vector>

namespace octet {

/// One paragraph of the register "Explanation".
struct ExplanationParagraph {
    enum class Kind { modules, text, heading, work, warning, error };
    Kind kind = Kind::text;
    juce::String text;
    bool operator==(const ExplanationParagraph&) const = default;
};

/// What the register "Explanation" shows for each state, from the top.
std::vector<ExplanationParagraph> explanationParagraphs(const ExplanationView&);

class ExplanationSection final : public juce::Component {
public:
    static constexpr int kMinimumHeight = 224;

    ExplanationSection();

    /// The button of the register "Explanation": explain, or connect a model.
    std::function<void()> onExplain;
    std::function<void()> onCancel;
    /// The user opened the register "Code", or the register "Explanation".
    std::function<void(bool isCode)> onRegister;
    /// Copies a text. The tests replace it, because they must not change the clipboard of the user.
    std::function<void(const juce::String&)> onCopy = juce::SystemClipboard::copyTextToClipboard;
    /// Tells a screen reader that the explanation is there, or why it is not.
    std::function<void(const juce::String&)> onAnnounce;

    void showRegister(bool isCode);
    /// `code` is empty if the track has no sound.
    void setView(const TrackView&, const ExplanationView&, const juce::String& code);
    void addPeak(float peak);

    void resized() override;

private:
    void showText();
    void showAction();
    void announceResult(const TrackView& next, const ExplanationView& nextExplanation);

    TrackView track_;
    ExplanationView explanation_;
    juce::String code_;
    bool isCode_ = false;
    std::vector<ExplanationParagraph> shown_; // empty while the register "Code" is open

    juce::TextButton explanationRegister_{"Explanation"};
    juce::TextButton codeRegister_{"Code"};
    juce::TextButton copy_{"Copy"};
    juce::Label levelLabel_;
    ReadOnlyText text_;
    LevelMeter meter_{LevelMeter::Direction::vertical};
    juce::TextButton action_;
    juce::TextButton cancel_{"Cancel"};
};

} // namespace octet
