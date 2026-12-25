#include "ui/PromptSection.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kMaximumPromptLength = 500;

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
    editor_.setTextToShowWhenEmpty("Describe an instrument and what it plays", theme::dim);
    editor_.setTooltip("Command and Return generate the track.");
    editor_.onTextChange = [this] { sendText(); };
    editor_.onGenerate = [this] {
        if (onGenerate)
            onGenerate();
    };
    addAndMakeVisible(editor_);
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

void PromptSection::setPrompt(std::uint64_t trackId, const juce::String& prompt) {
    // onTextChange comes later than the change of the text. An update of the session between the two must not
    // remove the new text.
    const bool isSameTrack = std::exchange(trackId_, trackId) == trackId;
    if (isSameTrack && prompt == sessionPrompt_)
        return;
    sessionPrompt_ = prompt;
    if (isSameTrack && editor_.getText() != knownText_)
        return;
    editor_.setText(prompt, juce::dontSendNotification);
    knownText_ = editor_.getText();
}

void PromptSection::setTrackName(const juce::String& name) {
    editor_.setTitle("Prompt of " + name);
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
    editor_.setBounds(area);
}

} // namespace octet
