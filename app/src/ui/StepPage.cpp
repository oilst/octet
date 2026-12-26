#include "ui/StepPage.h"
#include "plugin/KnobText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

constexpr int kRow = theme::smallControlHeight;
constexpr int kBackWidth = 56;
constexpr int kTrackNameWidth = 64;
constexpr int kRemoveNotesWidth = 96;
constexpr int kPickerHeight = 48;
constexpr int kOctaveWidth = 24;
constexpr int kResetAllWidth = 70;
constexpr int kNumSettings = 4; // Shift, Retrig, Fade and Condition
constexpr int kSettingTitleWidth = 60;
constexpr int kRetrigLengthWidth = 70;
constexpr int kNotWidth = 52;
constexpr int kPercentWidth = 48;
constexpr int kRatioWidth = 20;
constexpr int kColonWidth = 8;

constexpr int kOff = 1; // the first id of both lists
constexpr int kFirstRate = 2;
constexpr int kLimitOfShift = 50; // percent of a step
constexpr int kLimitOfFade = 100;

constexpr StepCondition::Kind kConditions[] = {StepCondition::Kind::probability, StepCondition::Kind::ratio,
                                               StepCondition::Kind::first};

const char* nameOf(StepCondition::Kind kind) {
    switch (kind) {
    case StepCondition::Kind::probability:
        return "Probability";
    case StepCondition::Kind::ratio:
        return "A:B";
    case StepCondition::Kind::first:
        return "1ST";
    }
    return "";
}

juce::String percentText(int percent) {
    return juce::String(percent) + " %";
}

/// A disabled or hidden component gives the focus to no component, and then no key goes to the editor (U6).
void enable(juce::Component& part, bool isEnabled, juce::Component& next) {
    if (!isEnabled && part.hasKeyboardFocus(true))
        next.grabKeyboardFocus();
    part.setEnabled(isEnabled);
}

void show(juce::Component& part, bool isVisible, juce::Component& next) {
    if (!isVisible && part.hasKeyboardFocus(true))
        next.grabKeyboardFocus();
    part.setVisible(isVisible);
}

/// The pitch of the step, or of the nearest step with a note before it, also across the start of the track.
int pitchNear(const SequencerView& view, int step) {
    const int numSteps = static_cast<int>(view.steps.size());
    for (int distance = 0; distance < numSteps; ++distance) {
        const auto before = static_cast<std::size_t>((step - distance + numSteps) % numSteps);
        const auto& notes = view.steps[before].notes;
        if (!notes.empty())
            return notes.front().pitch;
    }
    return 48 + view.scale.root;
}

} // namespace

const int StepPage::kSettingsHeight =
    theme::spaceM + kNumSettings * kRow + (kNumSettings - 1) * theme::spaceS;

StepPage::StepPage(TrackActions& actions) : actions_(actions) {
    juce::Component* const parts[] = {
        &back_,     &isOn_,           &removeNotes_, &afterEnd_, &lower_,       &higher_,       &keyboard_,
        &drums_,    &listView_,       &soundTitle_,  &resetAll_, &knobPages_,   &shiftTitle_,   &shift_,
        &retrigTitle_, &rate_,        &retrigLength_, &fadeTitle_, &fade_,     &conditionTitle_, &condition_,
        &percent_,  &ratioA_,         &colon_,       &ratioB_,   &isInverted_};
    for (auto* part : parts)
        addAndMakeVisible(part);
    for (auto& knob : knobs_) {
        knob = std::make_unique<KnobControl>(KnobControl::Size::large, KnobControl::Mode::step);
        addAndMakeVisible(*knob);
    }
    listView_.setViewedComponent(&list_, false);
    listView_.setScrollBarsShown(true, false);
    listView_.setWantsKeyboardFocus(false); // the Tab key goes to the rows in it
    listView_.setScrollBarThickness(theme::scrollBarWidth);
    afterEnd_.setColour(theme::dim);
    makeSectionTitle(soundTitle_, "Sound");
    makeSectionTitle(shiftTitle_, "Shift");
    makeSectionTitle(retrigTitle_, "Retrig");
    makeSectionTitle(fadeTitle_, "Fade");
    makeSectionTitle(conditionTitle_, "Condition");
    makeSectionTitle(colon_, ":");
    colon_.setJustificationType(juce::Justification::centred);

    back_.setTitle("Back to the track");
    back_.setTooltip("Shows the page of the track, and ends the selection of the step.");
    back_.onClick = [this] { actions_.selectStep(-1); };
    connectNotes();
    connectKnobs();
    connectSettings();
}

StepPage::~StepPage() {
    cancelInteraction(); // the end of a drag uses other parts of the page
}

// --- edits ---

bool StepPage::edit(std::uint64_t gesture, const PatternAction& action) {
    isEditDone_ = actions_.editPattern(view_, gesture, action);
    isViewOld_ |= isEditDone_;
    return isEditDone_;
}

/// The action reads the settings of the version and not the view, because the view can be one update older.
bool StepPage::editRetrig(std::uint64_t gesture, const std::function<void(Retrig&)>& change) {
    return edit(gesture, [&, step = step_](PatternData& data, const Scale&) {
        const auto* settings = findSettings(data.stepSettings, step);
        auto retrig = settings != nullptr && settings->retrig ? *settings->retrig : Retrig();
        change(retrig);
        return setRetrig(data, step, retrig);
    });
}

bool StepPage::editCondition(std::uint64_t gesture, const std::function<void(StepCondition&)>& change) {
    return edit(gesture, [&, step = step_](PatternData& data, const Scale&) {
        const auto* settings = findSettings(data.stepSettings, step);
        auto condition = settings != nullptr && settings->condition ? *settings->condition : StepCondition();
        change(condition);
        return setCondition(data, step, condition);
    });
}

/// One drag, one movement of the wheel, one key and one typed value are each one change for undo.
void StepPage::connectGesture(ValueControl& control, void (StepPage::*show)()) {
    control.onGestureStart = [this] { gesture_ = TrackActions::newGesture(); };
    control.onGestureEnd = [this, show] {
        if (!isEditDone_)
            (this->*show)(); // the control has a value that the step does not have
    };
}

/// A slider from -limit to limit percent, in full numbers.
void StepPage::connectPercent(Fader& fader, int limit, std::function<void(double)> onChange) {
    const auto percentAt = [limit](double position) {
        return juce::roundToInt((position * 2.0 - 1.0) * limit);
    };
    fader.setWheelNeedsFocus(true);
    fader.setFullSteps(0.5 / limit);
    fader.textForPosition = [percentAt](double position) { return percentText(percentAt(position)); };
    fader.positionForText = [limit](const juce::String& text) -> std::optional<double> {
        const auto number = parseNumber(text.toStdString());
        return number ? std::optional((*number / limit + 1.0) * 0.5) : std::nullopt;
    };
    fader.onChange = [onChange, percentAt](double position) { onChange(percentAt(position) / 100.0); };
    fader.onReset = [onChange = std::move(onChange)] { onChange(0.0); };
}

void StepPage::connectNotes() {
    isOn_.setTooltip("Off: the step is silent, without its retrig and its knob values. It keeps its data.");
    isOn_.onClick = [this] {
        const bool isMuted = !isOn_.getToggleState();
        edit(0, [step = step_, isMuted](PatternData& data, const Scale&) {
            return setStepMuted(data, step, isMuted);
        });
    };
    removeNotes_.setTooltip("Removes all notes of the step. The settings of the step stay.");
    removeNotes_.onClick = [this] { actions_.removeNotes(view_, step_); };
    lower_.setTitle("One octave lower");
    lower_.setTooltip("Shows lower keys.");
    lower_.onClick = [this] { keyboard_.moveOctaves(-1); };
    higher_.setTitle("One octave higher");
    higher_.setTooltip("Shows higher keys.");
    higher_.onClick = [this] { keyboard_.moveOctaves(1); };
    keyboard_.onPitch = drums_.onPitch = [this](int pitch) { actions_.togglePitch(view_, step_, pitch); };
    list_.onChange = [this](Note& note, const Note& wanted, std::uint64_t gesture) {
        return edit(gesture, [&](PatternData& data, const Scale& scale) {
            return changeNote(data, note, wanted, scale);
        });
    };
    list_.onRemove = [this](const Note& note) {
        edit(0, [&](PatternData& data, const Scale& scale) { return removeNote(data, note, scale); });
    };
}

/// A step value is not a parameter of the host. The knob thus sends no gesture to the host, and it does not
/// lock (K4, K5).
void StepPage::connectKnobs() {
    for (int i = 0; i < kKnobsPerPage; ++i) {
        auto& control = *knobs_[static_cast<std::size_t>(i)];
        connectGesture(control, &StepPage::showKnobs);
        control.onChange = [this, i](double position) {
            const int knob = firstKnob_ + i;
            const auto& normal = trackKnobs_[static_cast<std::size_t>(knob)];
            const double value = normal.fromNormalised(position); // in the range of the knob
            edit(gesture_,
                 [&](PatternData& data, const Scale&) { return setStepValue(data, step_, knob, value); });
        };
        control.onReset = [this, i] {
            edit(gesture_, [&](PatternData& data, const Scale&) {
                return setStepValue(data, step_, firstKnob_ + i, {});
            });
        };
    }
    knobPages_.onPage = [this](KnobPage page) { actions_.selectKnobPage(view_.trackId, page); };
    knobPages_.onFocusLost = [this] { knobs_.front()->grabKeyboardFocus(); };
    resetAll_.onClick = [this] {
        edit(0, [this](PatternData& data, const Scale&) { return clearStepValues(data, step_); });
    };
}

void StepPage::connectSettings() {
    shift_.setTooltip("Plays the step earlier or later, by half a step at most. Double-click to reset.");
    connectGesture(shift_, &StepPage::showSettings);
    connectPercent(shift_, kLimitOfShift, [this](double shift) {
        edit(gesture_, [&](PatternData& data, const Scale&) { return setShift(data, step_, shift); });
    });

    rate_.addItem("Off", kOff);
    for (std::size_t i = 0; i < kRetrigRates.size(); ++i)
        rate_.addItem(juce::String(std::string(name(kRetrigRates[i]))), kFirstRate + static_cast<int>(i));
    rate_.setTooltip("Repeats the notes of the step. The value is the time between two hits. T: triplet.");
    rate_.onChoice = [this](int id) {
        const int index = id - kFirstRate;
        const bool isDone =
            index < 0 ? edit(0, [this](PatternData& data,
                                       const Scale&) { return setRetrig(data, step_, std::nullopt); })
                      : editRetrig(0, [index](Retrig& retrig) {
                            retrig.rate = kRetrigRates[static_cast<std::size_t>(index)];
                        });
        if (!isDone)
            showRetrig();
    };
    retrigLength_.setRange(1, kMaxSteps);
    retrigLength_.textForValue = [](double steps) {
        return juce::String(juce::roundToInt(steps)) + (steps == 1.0 ? " step" : " steps");
    };
    retrigLength_.setTooltip("How long the retrig repeats the notes. It stops at the end of the track.");
    connectGesture(retrigLength_, &StepPage::showRetrig);
    retrigLength_.onValue = [this](double steps) {
        editRetrig(gesture_, [&](Retrig& retrig) { retrig.length = juce::roundToInt(steps); });
    };
    fade_.setTooltip("Below 0, the retrig fades out. Above 0, it fades in. Double-click to reset.");
    connectGesture(fade_, &StepPage::showRetrig);
    connectPercent(fade_, kLimitOfFade, [this](double fade) {
        editRetrig(gesture_, [&](Retrig& retrig) { retrig.fade = fade; });
    });

    condition_.addItem("Off", kOff);
    for (const auto kind : kConditions)
        condition_.addItem(nameOf(kind), condition_.getNumItems() + kOff);
    condition_.setTooltip("When the step plays. Probability: by chance. A:B: in cycle A of each B cycles of "
                          "the track. 1ST: only in the first cycle.");
    condition_.onChoice = [this](int id) {
        const int index = id - kOff - 1;
        const bool isDone =
            index < 0 ? edit(0, [this](PatternData& data,
                                       const Scale&) { return setCondition(data, step_, std::nullopt); })
                      : editCondition(0, [index](StepCondition& condition) {
                            condition.kind = kConditions[index];
                        });
        if (!isDone)
            showCondition();
    };
    const auto connect = [this](NumberField& field, void (*change)(StepCondition&, int)) {
        connectGesture(field, &StepPage::showCondition);
        field.onValue = [this, change](double value) {
            editCondition(gesture_, [&](StepCondition& c) { change(c, juce::roundToInt(value)); });
        };
    };
    percent_.setRange(1, kMaxPercent);
    percent_.textForValue = [](double percent) { return percentText(juce::roundToInt(percent)); };
    connect(percent_, [](StepCondition& c, int percent) { c.percent = percent; });
    connect(ratioA_, [](StepCondition& c, int a) { c.a = a; });
    ratioB_.setRange(kMinRatioCycles, kMaxRatioCycles);
    connect(ratioB_, [](StepCondition& c, int b) { c.b = b; });
    isInverted_.setTooltip("The step plays in all cycles in which it does not play without this tick.");
    isInverted_.onClick = [this] {
        editCondition(0, [this](StepCondition& c) { c.inverted = isInverted_.getToggleState(); });
    };
}

// --- view ---

void StepPage::cancelInteraction() {
    list_.cancelInteraction();
    for (auto& knob : knobs_)
        knob->cancelInteraction();
    ValueControl* const controls[] = {&shift_, &retrigLength_, &fade_, &percent_, &ratioA_, &ratioB_};
    for (auto* control : controls)
        control->cancelInteraction();
    for (auto* box : {&rate_, &condition_})
        box->cancelChoice();
}

void StepPage::setView(const SequencerView& view, const KnobList& knobs, int step) {
    jassert(step >= 0 && step < static_cast<int>(view.steps.size()));
    const bool isNewStep = step != step_ || !view.isSameVersion(view_);
    // A pad can show a different knob page while this page is hidden and has the steps of a different track.
    const bool isNewKnobPage = actions_.knobPage(view.trackId) != shownPage_;
    // After an edit and its undo, the view can be equal, but a control can still have the value of the edit.
    if (!isNewStep && !isNewKnobPage && view == view_ && knobs == trackKnobs_ && !isViewOld_)
        return;
    isViewOld_ = false;
    if ((isNewStep || isNewKnobPage) && step_ >= 0)
        cancelInteraction(); // with the old step, because the end of a drag shows its values
    if (isNewStep || view != view_)
        repaint(); // not if only a knob of the track moves
    view_ = view;
    trackKnobs_ = knobs;
    step_ = step;
    if (isNewStep)
        setTitles();
    showNotes();
    if (isNewStep) {
        picker().showPitch(pitchNear(view_, step_));
        listView_.setViewPosition(0, 0);
    }
    showKnobs();
    showKnobPages();
    showSettings();
}

void StepPage::showKnobPage() {
    if (step_ < 0)
        return;
    for (auto& knob : knobs_)
        knob->cancelInteraction(); // with the old knob
    showKnobs();
    showKnobPages();
}

void StepPage::setTitles() {
    const auto stepName = "step " + juce::String(step_ + 1);
    const auto of = " of " + stepName;
    setTitle("Step " + juce::String(step_ + 1) + " of track " + juce::String(view_.trackNumber()));
    isOn_.setTitle("Step on, " + stepName);
    removeNotes_.setTitle("Remove the notes" + of);
    keyboard_.setTitle("Notes" + of);
    drums_.setTitle("Notes" + of);
    soundTitle_.setText("Sound" + of, juce::dontSendNotification);
    resetAll_.setTitle("Reset all knobs" + of);
    shift_.setTitle("Shift" + of);
    rate_.setTitle("Retrig" + of);
    retrigLength_.setTitle("Length of the retrig" + of);
    fade_.setTitle("Fade of the retrig" + of);
    condition_.setTitle("Condition" + of);
    percent_.setTitle("Probability" + of);
    ratioA_.setTitle("A of the condition" + of);
    ratioB_.setTitle("B of the condition" + of);
    isInverted_.setTitle("Not, condition" + of);
}

NotePicker& StepPage::picker() {
    if (view_.pitched)
        return keyboard_;
    return drums_;
}

void StepPage::showNotes() {
    const auto colour = theme::slotColour(view_.slot);
    const auto& notes = content().notes;
    const bool isAfterEnd = step_ >= view_.playedSteps;
    show(isOn_, !isAfterEnd, back_);
    show(removeNotes_, !isAfterEnd, back_);
    afterEnd_.setText(isAfterEnd ? "This step is after the end of the track. It does not play."
                                 : juce::String());
    afterEnd_.setVisible(isAfterEnd);
    isOn_.setToggleState(!content().muted, juce::dontSendNotification);
    enable(removeNotes_, !notes.empty(), isOn_.isVisible() ? static_cast<juce::Component&>(isOn_) : back_);

    keyboard_.setScale(view_.scale);
    drums_.setDrums(view_.drums);
    picker().setVisible(true);
    show(keyboard_, view_.pitched, picker());
    show(drums_, !view_.pitched, picker());
    show(lower_, view_.pitched, picker());
    show(higher_, view_.pitched, picker());
    for (NotePicker* notePicker : {static_cast<NotePicker*>(&keyboard_), static_cast<NotePicker*>(&drums_)}) {
        notePicker->setAccentColour(colour);
        notePicker->setNotes(notes);
    }
    if (notes.empty() && list_.hasKeyboardFocus(true))
        picker().grabKeyboardFocus();
    list_.setNotes(notes, view_.pitched);
    layoutNotes();
}

void StepPage::showKnobs() {
    const auto& values = content().settings.values;
    shownPage_ = actions_.knobPage(view_.trackId);
    firstKnob_ = firstKnobOf(trackKnobs_, shownPage_);
    for (std::size_t i = 0; i < knobs_.size(); ++i) {
        const auto knob = static_cast<std::size_t>(firstKnob_) + i;
        knobs_[i]->setAccentColour(theme::slotColour(view_.slot));
        knobs_[i]->setStepKnob(trackKnobs_[knob], values[knob], step_,
                               trackKnobs_.hasPages() ? nameOf(shownPage_) : juce::String());
    }
    enable(resetAll_, content().settings.hasValue(), *knobs_.front());
}

/// The locks of the track, and the values of this step.
void StepPage::showKnobPages() {
    const auto& values = content().settings.values;
    const auto numValues =
        std::count_if(values.begin(), values.end(), [](const auto& value) { return value.has_value(); });
    knobPages_.setAccentColour(theme::slotColour(view_.slot));
    if (!trackKnobs_.hasPages()) {
        resetAll_.setTooltip("Removes the values of all knobs from this step.");
        knobPages_.showNoPages(true);
        return;
    }
    resetAll_.setTooltip("Removes the " +
                         (numValues == 1 ? juce::String("1 value") : juce::String(numValues) + " values") +
                         " of this step, on all knob pages.");
    auto views = makeKnobPageViews(trackKnobs_);
    for (std::size_t i = 0; i < values.size(); ++i)
        views[i / kKnobsPerPage].valuesOfStep += values[i].has_value();
    knobPages_.showPages(actions_.knobPage(view_.trackId), views,
                         "track " + juce::String(view_.trackNumber()));
}

void StepPage::showSettings() {
    for (auto* fader : {&shift_, &fade_})
        fader->setAccentColour(theme::slotColour(view_.slot));
    shift_.setPosition(content().settings.shift * 100.0 / kLimitOfShift * 0.5 + 0.5);
    showRetrig();
    showCondition();
}

void StepPage::showRetrig() {
    const auto& retrig = content().settings.retrig;
    const Retrig shown = retrig.value_or(Retrig());
    const auto rate = std::find(kRetrigRates.begin(), kRetrigRates.end(), shown.rate);
    const int id = kFirstRate + static_cast<int>(rate - kRetrigRates.begin());
    if (!rate_.hasNewChoice())
        rate_.showId(retrig ? id : kOff);
    retrigLength_.setValue(shown.length);
    fade_.setPosition((shown.fade + 1.0) * 0.5);
    enable(retrigLength_, retrig.has_value(), rate_);
    enable(fade_, retrig.has_value(), rate_);
}

void StepPage::showCondition() {
    const auto& condition = content().settings.condition;
    const StepCondition shown = condition.value_or(StepCondition());
    const auto isKind = [&](StepCondition::Kind kind) { return condition && condition->kind == kind; };
    int id = kOff;
    for (int i = 0; i < static_cast<int>(std::size(kConditions)); ++i)
        if (isKind(kConditions[i]))
            id = kOff + 1 + i;
    if (!condition_.hasNewChoice())
        condition_.showId(id);
    percent_.setValue(shown.percent);
    ratioB_.setValue(shown.b);
    ratioA_.setRange(1, shown.b);
    ratioA_.setValue(shown.a);
    isInverted_.setToggleState(shown.inverted, juce::dontSendNotification);
    show(percent_, isKind(StepCondition::Kind::probability), condition_);
    const bool isRatio = isKind(StepCondition::Kind::ratio);
    show(ratioA_, isRatio, condition_);
    show(ratioB_, isRatio, condition_);
    colon_.setVisible(isRatio);
    enable(isInverted_, condition.has_value(), condition_);
}

// --- layout ---

void StepPage::setPlaces(const Places& places) {
    notesArea_ = places.notes;
    titleArea_ = places.title;
    back_.setBounds(titleArea_.removeFromLeft(kBackWidth));
    titleArea_.removeFromLeft(theme::spaceM);
    layoutNotes();

    auto sound = places.soundTitle;
    resetAll_.setBounds(sound.removeFromRight(kResetAllWidth));
    soundTitle_.setBounds(sound);
    knobPages_.setBounds(places.knobPages);
    for (int i = 0; i < kKnobsPerPage; ++i)
        knobs_[static_cast<std::size_t>(i)]->setBounds(knobArea(places.knobs, i));

    auto area = places.knobs.withTop(places.knobs.getBottom()).withHeight(kSettingsHeight);
    area.removeFromTop(theme::spaceM);
    const auto nextRow = [&](juce::Label& title) {
        auto row = area.removeFromTop(kRow);
        area.removeFromTop(theme::spaceS);
        title.setBounds(row.removeFromLeft(kSettingTitleWidth));
        return row;
    };
    shift_.setBounds(nextRow(shiftTitle_));
    auto row = nextRow(retrigTitle_);
    retrigLength_.setBounds(row.removeFromRight(kRetrigLengthWidth));
    rate_.setBounds(row.withTrimmedRight(theme::spaceS));
    fade_.setBounds(nextRow(fadeTitle_));
    row = nextRow(conditionTitle_);
    isInverted_.setBounds(row.removeFromRight(kNotWidth));
    auto numbers = row.removeFromRight(kPercentWidth);
    percent_.setBounds(numbers);
    ratioA_.setBounds(numbers.removeFromLeft(kRatioWidth));
    colon_.setBounds(numbers.removeFromLeft(kColonWidth));
    ratioB_.setBounds(numbers);
    condition_.setBounds(row.withTrimmedRight(theme::spaceS));
}

/// The list gets the height that remains, so the rows of F2 and F4 on the page "Track" make it higher.
void StepPage::layoutNotes() {
    auto area = notesArea_;
    const int textHeight = afterEnd_.heightFor(area.getWidth());
    auto row = area.removeFromTop(juce::jmax(kRow, textHeight));
    afterEnd_.setBounds(row.withSizeKeepingCentre(row.getWidth(), textHeight));
    removeNotes_.setBounds(row.removeFromRight(kRemoveNotesWidth).withHeight(kRow));
    isOn_.setBounds(row.withHeight(kRow));
    isOn_.changeWidthToFitText();
    area.removeFromTop(theme::spaceS);
    auto keys = area.removeFromTop(kPickerHeight);
    drums_.setBounds(keys);
    lower_.setBounds(keys.removeFromLeft(kOctaveWidth));
    higher_.setBounds(keys.removeFromRight(kOctaveWidth));
    keyboard_.setBounds(keys.reduced(theme::spaceXs, 0));
    area.removeFromTop(theme::spaceS);
    noNotesArea_ = area.withHeight(kRow);
    listView_.setBounds(area);
    const bool scrolls = list_.preferredHeight() > area.getHeight();
    list_.setSize(area.getWidth() - (scrolls ? theme::scrollBarWidth + theme::spaceXs : 0),
                  list_.preferredHeight());
}

void StepPage::paint(juce::Graphics& g) {
    if (step_ < 0)
        return;
    auto area = titleArea_;
    g.setColour(theme::dim);
    g.setFont(theme::mono(theme::typeSmall, true));
    g.drawText("track " + juce::String(view_.trackNumber()), area.removeFromRight(kTrackNameWidth),
               juce::Justification::centredRight, false);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeHeading, true));
    g.drawText("Step " + juce::String(step_ + 1), area, juce::Justification::centredLeft, true);
    if (content().notes.empty()) {
        g.setColour(theme::dim);
        g.setFont(theme::font(theme::typeSmall));
        g.drawText("No notes", noNotesArea_, juce::Justification::centredLeft, false);
    }
}

} // namespace octet
