// The page "Step" of the side panel: everything about the selected step (F6). It is in the place of the page
// "Track", and the large knobs are at the same place on both pages.
#pragma once
#include "ui/ChoiceBox.h"
#include "ui/Fader.h"
#include "ui/KnobControl.h"
#include "ui/KnobPageButtons.h"
#include "ui/NoteList.h"
#include "ui/NotePicker.h"
#include "ui/NumberField.h"
#include "ui/TextBlock.h"
#include "ui/TrackActions.h"

namespace octet {

class StepPage final : public juce::Component {
public:
    /// The places that both pages share. The settings of the step are below the knobs.
    struct Places {
        juce::Rectangle<int> title;
        juce::Rectangle<int> notes; // between the title or the message, and the title of the knobs
        juce::Rectangle<int> soundTitle; // one row, above the knob pages
        juce::Rectangle<int> knobPages;
        juce::Rectangle<int> knobs;
    };
    /// The height below the knobs, with the gap.
    static const int kSettingsHeight;

    explicit StepPage(TrackActions&);
    ~StepPage() override;

    void setPlaces(const Places&);
    /// Shows a step of the view, which must have it. `knobs` has the normal values of the track.
    void setView(const SequencerView&, const KnobList& knobs, int step);
    /// The knob page of the track changed (F7). It ends a drag and a value field of the knobs.
    void showKnobPage();
    /// Ends all drags and value fields.
    void cancelInteraction();
    KnobControl& knob(std::size_t index) { return *knobs_[index]; }
    KnobPageButtons& knobPages() { return knobPages_; }

    void paint(juce::Graphics&) override;

private:
    using ChangeSettings = std::function<PatternResult(PatternData&, StepSettings)>;

    void connectNotes();
    void connectKnobs();
    void connectSettings();
    /// `control` moves a value from 0 to 1. `show` is the function that shows the value of the view.
    void connectGesture(ValueControl& control, void (StepPage::*show)());
    void connectPercent(Fader&, int limit, std::function<void(double part)> onChange);

    const SequencerStep& content() const { return view_.steps[static_cast<std::size_t>(step_)]; }
    /// Changes the step. False: nothing changed, also because of a limit.
    bool edit(std::uint64_t gesture, const PatternAction&);
    bool editRetrig(std::uint64_t gesture, const std::function<void(Retrig&)>&);
    bool editCondition(std::uint64_t gesture, const std::function<void(StepCondition&)>&);

    void setTitles();
    void showNotes();
    void showKnobs();
    void showKnobPages();
    void showSettings();
    void showRetrig();
    void showCondition();
    void layoutNotes();
    NotePicker& picker();

    TrackActions& actions_;
    SequencerView view_;
    KnobList trackKnobs_;
    int step_ = -1; // no step yet
    std::uint64_t gesture_ = 0;
    bool isEditDone_ = true; // the last change of the gesture
    bool isViewOld_ = false; // an edit of this page came after the view

    juce::Rectangle<int> titleArea_;
    juce::Rectangle<int> notesArea_;
    juce::Rectangle<int> noNotesArea_;

    juce::TextButton back_{"Track"};
    juce::ToggleButton isOn_{"Step on"};
    juce::TextButton removeNotes_{"Remove notes"};
    TextBlock afterEnd_;
    juce::TextButton lower_{"<"};
    juce::TextButton higher_{">"};
    NoteKeyboard keyboard_;
    DrumList drums_;
    juce::Viewport listView_;
    NoteList list_;

    juce::Label soundTitle_;
    juce::TextButton resetAll_{"Reset all"};
    KnobPageButtons knobPages_; // F7
    std::array<std::unique_ptr<KnobControl>, kKnobsPerPage> knobs_;
    KnobPage shownPage_ = KnobPage::texture;
    int firstKnob_ = 0; // of the part, on the knob page that shows

    juce::Label shiftTitle_;
    Fader shift_{Fader::Style::centred};
    juce::Label retrigTitle_;
    ChoiceBox rate_;
    NumberField retrigLength_;
    juce::Label fadeTitle_;
    Fader fade_{Fader::Style::centred};
    juce::Label conditionTitle_;
    ChoiceBox condition_;
    NumberField percent_;
    NumberField ratioA_;
    juce::Label colon_;
    NumberField ratioB_;
    juce::ToggleButton isInverted_{"Not"};
};

} // namespace octet
