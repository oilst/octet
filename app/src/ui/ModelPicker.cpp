#include "ui/ModelPicker.h"
#include "ui/OctetLookAndFeel.h"
#include <algorithm>

namespace octet {
namespace {

constexpr int kRowHeight = 24;
constexpr int kMarkGap = theme::spaceM;
constexpr int kDotArea = 16;
constexpr float kDotSize = 7.0f;

juce::String toText(const std::string& text) {
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

bool hasWords(const ModelChoice& choice, const juce::StringArray& words) {
    const auto text = toText(choice.name + " " + choice.id);
    return std::all_of(words.begin(), words.end(),
                       [&](const auto& word) { return text.containsIgnoreCase(word); });
}

bool isInShortList(const ModelChoice& choice) {
    return choice.isTested || choice.isInShortList;
}

bool isEarlier(const ModelChoice& a, const ModelChoice& b) {
    return toText(a.name).compareNatural(toText(b.name)) < 0;
}

} // namespace

std::vector<ModelChoice> filterModels(const std::vector<ModelChoice>& models, const std::string& selected,
                                      const ModelFilter& filter) {
    auto words = juce::StringArray::fromTokens(filter.text, false);
    words.removeEmptyStrings();
    std::vector<ModelChoice> found;
    for (const auto& choice : models)
        if ((isInShortList(choice) || filter.withNotTested || choice.id == selected) &&
            hasWords(choice, words))
            found.push_back(choice);
    const auto others =
        std::stable_partition(found.begin(), found.end(), [](const auto& choice) { return choice.isTested; });
    const auto rest = std::stable_partition(others, found.end(), isInShortList);
    std::stable_sort(others, rest, isEarlier);
    std::stable_sort(rest, found.end(), isEarlier);
    return found;
}

bool ModelPicker::FilterField::keyPressed(const juce::KeyPress& key) {
    for (const int code : {juce::KeyPress::upKey, juce::KeyPress::downKey, juce::KeyPress::pageUpKey,
                           juce::KeyPress::pageDownKey, juce::KeyPress::returnKey})
        if (key == juce::KeyPress(code))
            return onListKey(key);
    return TextEditor::keyPressed(key);
}

ModelPicker::ModelPicker() {
    setTitle("Models");
    title_.setText({}, "Select a model");
    filter_.setFont(theme::font(theme::typeBody));
    filter_.setIndents(theme::spaceM, 0);
    filter_.setJustification(juce::Justification::centredLeft);
    filter_.setTextToShowWhenEmpty("Type a part of the name", theme::dim);
    filter_.setTitle("Filter for the names of the models");
    filter_.onListKey = [this](const juce::KeyPress& key) { return list_.keyPressed(key); };
    filter_.onTextChange = [this] { showModels(); };
    filter_.onEscapeKey = [this] { close(); };
    showAll_.setClickingTogglesState(true);
    showAll_.onClick = [this] { showModels(); };
    close_.setTooltip("Closes the list. The model does not change.");
    close_.onClick = [this] { close(); };

    list_.setTitle("Models");
    list_.setModel(this);
    list_.setRowHeight(kRowHeight);
    list_.setOutlineThickness(1);
    list_.setColour(juce::ListBox::backgroundColourId, theme::field);
    list_.setColour(juce::ListBox::outlineColourId, theme::line);
    list_.getViewport()->setScrollBarThickness(theme::scrollBarWidth);
    empty_.setColour(theme::dim);
    juce::Component* const parts[] = {&title_, &filter_, &showAll_, &close_, &list_, &empty_, &note_};
    for (auto* part : parts)
        addAndMakeVisible(part);
}

void ModelPicker::setModels(const std::vector<ModelChoice>& models, const std::string& selected) {
    if (models == offered_ && selected == selected_)
        return;
    offered_ = models_ = models;
    selected_ = selected;
    // The user can have a model that the provider does not offer now. It must not disappear without a word.
    isSelectedOffered_ =
        selected.empty() ||
        std::any_of(models.begin(), models.end(), [&](const auto& choice) { return choice.id == selected; });
    if (!isSelectedOffered_)
        models_.push_back({selected, selected, false});
    if (isVisible())
        showModels();
}

void ModelPicker::open() {
    filter_.setText({}, juce::dontSendNotification);
    setVisible(true);
    showModels();
    if (filter_.isShowing())
        filter_.grabKeyboardFocus();
}

void ModelPicker::close() {
    if (!isVisible())
        return;
    const bool hadFocus = hasKeyboardFocus(true);
    setVisible(false);
    if (onClose)
        onClose(hadFocus);
}

void ModelPicker::choose(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto id = shown_[static_cast<std::size_t>(row)].id;
    if (onChoose)
        onChoose(id);
    close();
}

/// The models that only "Show all" adds.
int ModelPicker::hiddenCount() const {
    return static_cast<int>(std::count_if(models_.begin(), models_.end(), [&](const auto& choice) {
        return !isInShortList(choice) && choice.id != selected_;
    }));
}

void ModelPicker::showModels() {
    shown_ = filterModels(models_, selected_, {showAll_.getToggleState(), filter_.getText()});
    showAll_.setVisible(hiddenCount() > 0);
    showNote();
    resized();
    list_.updateContent();
    const auto current = std::find_if(shown_.begin(), shown_.end(),
                                      [&](const auto& choice) { return choice.id == selected_; });
    const bool isCurrentShown = current != shown_.end() && filter_.isEmpty();
    const int row = isCurrentShown ? static_cast<int>(current - shown_.begin()) : 0;
    list_.selectRow(row);
    list_.scrollToEnsureRowIsOnscreen(row);
    list_.repaint();
}

void ModelPicker::showNote() {
    const int hidden = hiddenCount();
    const bool showsAll = showAll_.getToggleState();
    if (!shown_.empty())
        empty_.setText({});
    else
        empty_.setText(hidden > 0 && !showsAll ? "No model of the short list has this text in its name. "
                                                 "Click Show all to look at all models."
                                               : "No model has this text in its name.");
    const juce::String lead = juce::String(kNotTestedText) + ": ";
    if (hidden > 0 && !showsAll)
        note_.setText(juce::String(hidden) + (hidden == 1 ? " more model." : " more models.") +
                          " Click Show all to see " + (hidden == 1 ? "it." : "them."),
                      lead);
    else if (std::any_of(offered_.begin(), offered_.end(), [](const auto& c) { return !c.isTested; }))
        note_.setText("nobody measured the tracks of these models. A track can be bad, or a model can fail.",
                      lead);
    else
        note_.setText({});
}

juce::String ModelPicker::markOf(const ModelChoice& choice) const {
    if (choice.id == selected_ && !isSelectedOffered_)
        return "Not in the list of the provider";
    return choice.isTested ? juce::String() : juce::String(kNotTestedText);
}

// --- rows ---

void ModelPicker::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool isRowSelected) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto& choice = shown_[static_cast<std::size_t>(row)];
    auto area = juce::Rectangle<int>(width, height).withTrimmedRight(theme::spaceM);
    if (isRowSelected) {
        g.setColour(theme::line);
        g.fillRect(area.withTrimmedRight(-theme::spaceM));
    }
    const auto dot = area.removeFromLeft(theme::spaceS + kDotArea).withTrimmedLeft(theme::spaceS).toFloat();
    if (choice.id == selected_) {
        g.setColour(theme::accent);
        g.fillEllipse(dot.withSizeKeepingCentre(kDotSize, kDotSize));
    }
    if (const auto mark = markOf(choice); mark.isNotEmpty()) {
        const auto font = theme::font(theme::typeSmall);
        g.setFont(font);
        g.setColour(theme::warning);
        const int markWidth = juce::GlyphArrangement::getStringWidthInt(font, mark) + 1;
        g.drawText(mark, area.removeFromRight(markWidth), juce::Justification::centredRight, false);
        area.removeFromRight(kMarkGap);
    }
    g.setColour(theme::text);
    g.setFont(theme::font(theme::typeBody, choice.id == selected_));
    g.drawText(toText(choice.name), area, juce::Justification::centredLeft, true);
}

juce::String ModelPicker::getNameForRow(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto& choice = shown_[static_cast<std::size_t>(row)];
    const auto mark = markOf(choice);
    return toText(choice.name) + (choice.id == selected_ ? ", selected" : "") +
           (mark.isEmpty() ? juce::String() : ", " + mark);
}

juce::String ModelPicker::getTooltipForRow(int row) {
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto& choice = shown_[static_cast<std::size_t>(row)];
    const bool isIdUseful = !choice.id.empty() && choice.id != choice.name;
    return toText(choice.name) + (isIdUseful ? " (" + toText(choice.id) + ")" : juce::String());
}

// --- layout ---

bool ModelPicker::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::escapeKey))
        return false;
    close();
    return true;
}

void ModelPicker::resized() {
    auto area = getLocalBounds();
    auto top = area.removeFromTop(theme::controlHeight);
    close_.setBounds(top.removeFromRight(72));
    title_.setBounds(top.withSizeKeepingCentre(top.getWidth(), title_.heightFor(top.getWidth())));
    area.removeFromTop(theme::spaceS);
    auto row = area.removeFromTop(theme::controlHeight);
    if (showAll_.isVisible()) {
        showAll_.setBounds(row.removeFromRight(88));
        row.removeFromRight(theme::spaceS);
    }
    filter_.setBounds(row);
    area.removeFromTop(theme::spaceS);
    if (const int height = note_.heightFor(area.getWidth()); height > 0) {
        note_.setBounds(area.removeFromBottom(height));
        area.removeFromBottom(theme::spaceS);
    } else {
        note_.setBounds({});
    }
    list_.setBounds(area);
    empty_.setBounds(area.reduced(theme::spaceL, theme::spaceM));
}

void ModelPicker::paint(juce::Graphics& g) {
    g.fillAll(theme::pad);
}

} // namespace octet
