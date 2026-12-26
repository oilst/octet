#include "ui/PromptSection.h"
#include <utility>

namespace octet {
namespace {

constexpr int kMaximumPromptLength = 500;
constexpr int kHeightWithoutCheckboxes = 96;
constexpr int kLowFieldLoss = 8; // two lines still fit
constexpr int kCheckboxRow = theme::spaceS + theme::smallControlHeight;
constexpr int kAudioButtonWidth = 92;
constexpr int kKeepPlaceMs = 500; // longer than the time between the two clicks of a double-click

const juce::StringArray& styles() {
    static const juce::StringArray words{"house",     "techno",  "dub techno",    "acid",    "disco",
                                         "synthwave", "ambient", "drum and bass", "hip hop", "trap",
                                         "lo-fi",     "funk",    "UK garage",     "afrobeat"};
    return words;
}

const juce::StringArray& elements() {
    static const juce::StringArray words{
        "drums",       "kick and hats", "percussion", "bass",        "sub bass",         "acid line",
        "chords",      "pad",           "stabs",      "lead",        "arpeggio",         "pluck",
        "bells",       "piano",         "strings",    "noise sweep", "granular texture", "flute",
        "bowed string"};
    return words;
}

const juce::StringArray& moods() {
    static const juce::StringArray words{"dark",      "warm",     "dreamy",  "aggressive", "melancholic",
                                         "uplifting", "hypnotic", "playful", "tense",      "mellow",
                                         "gritty",    "spacious", "organic"};
    return words;
}

} // namespace

bool PromptSection::Field::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0))
        return TextEditor::keyPressed(key);
    if (onGenerate)
        onGenerate();
    return true;
}

/// As in JUCE, but the text of the empty field can have two lines. If not, the smallest window cuts it.
void PromptSection::Field::paintOverChildren(juce::Graphics& g) {
    if (isEmpty() && !hasKeyboardFocus(false)) {
        g.setColour(theme::dim);
        g.setFont(getFont());
        const auto area = getLocalBounds().reduced(getLeftIndent(), getTopIndent());
        g.drawFittedText(getTextToShowWhenEmpty(), area, juce::Justification::topLeft, 2, 1.0f);
    }
    getLookAndFeel().drawTextEditorOutline(g, getWidth(), getHeight(), *this);
}

PromptSection::PromptSection() {
    addPicker(style_, "Style", styles());
    addPicker(element_, "Element", elements());
    addPicker(mood_, "Mood", moods());

    editor_.setMultiLine(true, true);
    editor_.setReturnKeyStartsNewLine(true);
    editor_.setTabKeyUsedAsCharacter(false);
    editor_.setInputRestrictions(kMaximumPromptLength);
    editor_.setFont(theme::font(theme::typeBody));
    editor_.setIndents(theme::spaceM, theme::spaceS + 2);
    editor_.setTooltip("Command and Return generate or adapt the track.");
    editor_.onTextChange = [this] { sendText(); };
    editor_.onGenerate = [this] {
        if (onGenerate)
            onGenerate();
    };
    addAndMakeVisible(editor_);

    matchHarmony_.setTooltip(
        "Sends the notes of the other tracks that you hear now to the model, but no drums.");
    addCheckbox(matchHarmony_, onMatchHarmonyChange);
    addCheckbox(adapt_, onAdaptChange);
    keepComposition_.setTooltip("On: the notes and the settings of the steps stay the same. Off: the model "
                                "can change the notes.");
    addCheckbox(keepComposition_, onKeepCompositionChange);
    connectAudio();
    setAdapt({});
    setAudio({});
}

void PromptSection::connectAudio() {
    addAudio_.setTooltip("Loads an audio file. The model writes a part that fits with it, or imitates it.");
    addAudio_.onClick = [this] {
        sendAudioStart(); // it belongs to the file before
        if (onLoadAudio)
            onLoadAudio();
    };
    addAndMakeVisible(addAudio_);
    audio_.onModeChange = [this](AudioMode mode) {
        if (onAudioModeChange)
            onAudioModeChange(mode);
    };
    audio_.onStartChange = [this](double seconds) {
        if (onAudioStartChange)
            onAudioStartChange(seconds);
    };
    audio_.onRemove = [this] {
        placeHeight_ = theme::spaceS + audio_.getHeight();
        keepPlace_.startTimer(kKeepPlaceMs);
        if (onRemoveAudio)
            onRemoveAudio();
    };
    addChildComponent(audio_);
}

void PromptSection::addCheckbox(juce::ToggleButton& box, std::function<void(bool)>& onChange) {
    box.onClick = [&box, &onChange] {
        if (onChange)
            onChange(box.getToggleState());
    };
    addAndMakeVisible(box);
}

void PromptSection::addPicker(juce::ComboBox& box, const juce::String& name, const juce::StringArray& words) {
    box.addItemList(words, 1);
    box.setTextWhenNothingSelected(name);
    box.setTitle("Add a word to the prompt: " + name);
    box.setTooltip("Adds a word to the prompt");
    box.onChange = [this, &box] {
        const auto word = box.getText();
        const bool isWord = box.getSelectedId() > 0;
        box.setSelectedId(0, juce::dontSendNotification);
        if (isWord)
            appendWord(word);
    };
    addAndMakeVisible(box);
}

bool PromptSection::WordList::keyPressed(const juce::KeyPress& key) {
    const bool isArrow = key == juce::KeyPress::upKey || key == juce::KeyPress::downKey ||
                         key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey;
    return ComboBox::keyPressed(isArrow ? juce::KeyPress(juce::KeyPress::returnKey) : key);
}

void PromptSection::appendWord(const juce::String& word) {
    const auto text = editor_.getText().trim();
    if (!text.containsIgnoreCase(word))
        editor_.setText(text.isEmpty() ? word : text.trimCharactersAtEnd(",. ") + ", " + word);
    if (editor_.isShowing())
        editor_.grabKeyboardFocus();
    editor_.moveCaretToEnd();
}

void PromptSection::sendText() {
    const auto text = editor_.getText();
    if (text == knownText_)
        return;
    knownText_ = sessionPrompt_ = text;
    if (onPromptChange)
        onPromptChange(text);
}

void PromptSection::setPrompt(std::uint64_t sessionNumber, std::uint64_t trackId,
                              const juce::String& prompt) {
    // onTextChange comes later than the change of the text. An update of the session between the two must not
    // remove the new text.
    const bool isSameTrack = sessionNumber == sessionNumber_ && trackId == trackId_;
    sessionNumber_ = sessionNumber;
    trackId_ = trackId;
    if (isSameTrack && prompt == sessionPrompt_)
        return;
    sessionPrompt_ = prompt;
    if (isSameTrack && editor_.getText() != knownText_)
        return;
    editor_.setText(prompt, juce::dontSendNotification);
    knownText_ = editor_.getText();
}

void PromptSection::setTrackName(const juce::String& name) {
    trackName_ = name;
    editor_.setTitle("Prompt of " + name);
    for (auto* box : {&matchHarmony_, &adapt_, &keepComposition_})
        box->setTitle(box->getButtonText() + ", " + name);
}

void PromptSection::setMatchHarmony(bool isOn) {
    matchHarmony_.setToggleState(isOn, juce::dontSendNotification);
}

void PromptSection::setAdapt(const TrackView& track) {
    adapt_.setEnabled(track.canAdapt);
    adapt_.setToggleState(track.isAdaptOn, juce::dontSendNotification);
    adapt_.setTooltip(
        track.canAdapt
            ? "On: the model changes the sound that plays now. Off: the model writes a new sound."
        : track.hasPart ? "The current version needs a different backend. Generate a new sound first."
                        : "This track has no sound that the model can adapt.");
    keepComposition_.setToggleState(track.keepsComposition, juce::dontSendNotification);
    editor_.setTextToShowWhenEmpty(track.isAdaptOn ? "Describe the change, for example: darker, less reverb"
                                                   : "Describe an instrument and what it plays",
                                   theme::dim);
    if (keepComposition_.isVisible() == track.isAdaptOn)
        return;
    keepComposition_.setVisible(track.isAdaptOn);
    editor_.repaint(); // the text of the empty field
    resized();
}

void PromptSection::setAudio(const TrackView& track) {
    const bool isSameTrack = audioSession_ == track.sessionNumber && audioTrack_ == track.id;
    audioSession_ = track.sessionNumber;
    audioTrack_ = track.id;
    if (track.audio || !isSameTrack)
        keepPlace_.stopTimer();
    addAudio_.setButtonText(track.audio ? "Change audio" : "Add audio");
    addAudio_.setTitle(addAudio_.getButtonText() + ", " + trackName_);
    if (track.audio) {
        audio_.setView(*track.audio, trackName_, isSameTrack);
        audio_.setVisible(true);
    } else if (audio_.isVisible()) {
        hideAudio();
    }
    resized();
}

/// The keyboard focus goes to the button that brings a file back.
void PromptSection::hideAudio() {
    if (audio_.hasKeyboardFocus(true))
        addAudio_.grabKeyboardFocus();
    audio_.setVisible(false);
}

int PromptSection::audioHeight(int width) const {
    if (audio_.isVisible())
        return theme::spaceS + audio_.heightFor(width);
    return keepPlace_.isTimerRunning() ? placeHeight_ : 0;
}

int PromptSection::preferredHeight(int width, bool isLow) const {
    const bool isAdaptOn = keepComposition_.isVisible();
    return kHeightWithoutCheckboxes - (isLow && isAdaptOn ? kLowFieldLoss : 0) +
           (isAdaptOn ? 3 : 2) * kCheckboxRow + audioHeight(width);
}

void PromptSection::resized() {
    auto area = getLocalBounds();
    auto row = area.removeFromTop(theme::controlHeight);
    const int width = (row.getWidth() - 2 * theme::spaceS) / 3;
    style_.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(theme::spaceS);
    element_.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(theme::spaceS);
    mood_.setBounds(row);
    area.removeFromTop(theme::spaceS);
    if (const int height = audioHeight(getWidth()); height > 0)
        audio_.setBounds(area.removeFromBottom(height).withTrimmedTop(theme::spaceS));
    for (auto* box : {&keepComposition_, &adapt_, &matchHarmony_}) { // from the bottom
        if (!box->isVisible())
            continue;
        // It keeps its width, so that an update of the view does not repaint it.
        box->setBounds(area.removeFromBottom(theme::smallControlHeight).withWidth(box->getWidth()));
        box->changeWidthToFitText();
        area.removeFromBottom(theme::spaceS);
    }
    addAudio_.setBounds(adapt_.getBounds().withLeft(getWidth() - kAudioButtonWidth).withRight(getWidth()));
    editor_.setBounds(area);
}

} // namespace octet
