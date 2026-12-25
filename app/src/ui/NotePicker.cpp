#include "ui/NotePicker.h"
#include "ui/CellStrip.h"
#include "ui/StepText.h"
#include "ui/Theme.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

constexpr int kOctave = 12;
constexpr int kHighestPitch = 127;
constexpr int kHighestOctave = kHighestPitch / kOctave * kOctave; // its first key
constexpr int kWhiteKeys = 14;                                   // in two octaves
constexpr float kBlackWidth = 0.64f;                             // of a white key
constexpr float kBlackHeight = 0.58f;
constexpr float kMarkSize = 5.0f;
constexpr float kNameHeight = 10.0f;
constexpr float kNoteFrame = 2.0f;

/// The white key of the pitch in its octave, or the white key at the left side of a black key.
constexpr std::array<int, kOctave> kWhiteIndex{0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};

bool isBlack(int pitch) {
    const int degree = pitch % kOctave;
    return degree == 1 || degree == 3 || degree == 6 || degree == 8 || degree == 10;
}

} // namespace

// --- the common part ---

NotePicker::NotePicker() : accent_(theme::accent) {
    setWantsKeyboardFocus(true);
}

void NotePicker::setAccentColour(juce::Colour colour) {
    if (std::exchange(accent_, colour) != colour)
        repaint();
}

void NotePicker::setNotes(const std::vector<Note>& notes) {
    std::vector<int> pitches;
    for (const Note& note : notes)
        pitches.push_back(note.pitch);
    if (pitches == notes_)
        return;
    notes_ = std::move(pitches);
    repaint();
    announce();
}

bool NotePicker::hasNote(int pitch) const {
    return std::find(notes_.begin(), notes_.end(), pitch) != notes_.end();
}

void NotePicker::showPitch(int pitch) {
    if (std::exchange(cursor_, pitch) == pitch)
        return;
    repaint();
    announce();
}

void NotePicker::announce() {
    if (auto* handler = getAccessibilityHandler(); handler != nullptr && hasKeyboardFocus(false))
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
}

void NotePicker::change(int pitch) {
    if (onPitch && !areaOf(pitch).isEmpty())
        onPitch(pitch);
}

void NotePicker::paint(juce::Graphics& g) {
    paintPitches(g);
    if (!hasKeyboardFocus(false))
        return;
    g.setColour(theme::accent);
    g.drawRoundedRectangle(areaOf(cursor_).reduced(1.0f), theme::radiusS, theme::strokeFocus);
}

void NotePicker::mouseDown(const juce::MouseEvent& event) {
    pressedPitch_ = event.mods.isPopupMenu() ? -1 : pitchAt(event.position);
}

void NotePicker::mouseUp(const juce::MouseEvent& event) {
    const int pitch = std::exchange(pressedPitch_, -1);
    if (pitch < 0 || pitchAt(event.position) != pitch)
        return;
    showPitch(pitch);
    change(pitch);
}

bool NotePicker::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        showPitch(pitchBeside(-1, 0));
    else if (key.isKeyCode(juce::KeyPress::rightKey))
        showPitch(pitchBeside(1, 0));
    else if (key.isKeyCode(juce::KeyPress::upKey))
        showPitch(pitchBeside(0, 1));
    else if (key.isKeyCode(juce::KeyPress::downKey))
        showPitch(pitchBeside(0, -1));
    else if (key.isKeyCode(juce::KeyPress::returnKey))
        change(cursor_);
    else
        return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> NotePicker::createAccessibilityHandler() {
    return makeCursorHandler(
        *this, [this] { return describe(cursor_) + (hasNote(cursor_) ? ", on" : ", off"); },
        [this] { change(cursor_); });
}

// --- keyboard ---

NoteKeyboard::NoteKeyboard() {
    setTooltip("Click a key to add a note, or to remove it. A dot: the note is in the scale. A ring: the "
               "root of the scale.");
}

void NoteKeyboard::setScale(const Scale& scale) {
    if (std::exchange(scale_, scale) != scale)
        repaint();
}

void NoteKeyboard::showPitch(int pitch) {
    pitch = std::clamp(pitch, 0, kHighestPitch);
    const int first = pitch < firstPitch_              ? pitch / kOctave * kOctave
                      : pitch >= firstPitch_ + kNumKeys ? (pitch / kOctave - 1) * kOctave
                                                       : firstPitch_;
    if (std::exchange(firstPitch_, first) != first)
        repaint();
    NotePicker::showPitch(pitch);
}

/// The cursor moves with the keys. In the highest octave, some keys do not exist.
void NoteKeyboard::moveOctaves(int octaves) {
    const int first = std::clamp(firstPitch_ + octaves * kOctave, 0, kHighestOctave);
    const int moved = first - std::exchange(firstPitch_, first);
    if (moved == 0)
        return;
    repaint();
    showPitch(cursor() + moved);
}

bool NoteKeyboard::isInScale(int pitch) const {
    const auto degrees = intervals(scale_.type);
    const int degree = (pitch - scale_.root + kOctave) % kOctave;
    return std::find(degrees.begin(), degrees.end(), degree) != degrees.end();
}

bool NoteKeyboard::isRoot(int pitch) const {
    return (pitch - scale_.root) % kOctave == 0;
}

juce::Rectangle<float> NoteKeyboard::areaOf(int pitch) const {
    if (pitch < firstPitch_ || pitch >= firstPitch_ + kNumKeys || pitch > kHighestPitch)
        return {};
    const float width = static_cast<float>(getWidth()) / kWhiteKeys;
    const float height = static_cast<float>(getHeight());
    const int octave = (pitch - firstPitch_) / kOctave;
    const int white = octave * kWhiteKeys / 2 + kWhiteIndex[static_cast<std::size_t>(pitch % kOctave)];
    const float left = static_cast<float>(white) * width;
    if (!isBlack(pitch))
        return {left, 0.0f, width, height};
    const float blackWidth = width * kBlackWidth;
    return {left + width - blackWidth * 0.5f, 0.0f, blackWidth, height * kBlackHeight};
}

/// The black keys are above the white keys.
int NoteKeyboard::pitchAt(juce::Point<float> place) const {
    for (const bool wantsBlack : {true, false})
        for (int pitch = firstPitch_; pitch < firstPitch_ + kNumKeys; ++pitch)
            if (isBlack(pitch) == wantsBlack && areaOf(pitch).contains(place))
                return pitch;
    return -1;
}

int NoteKeyboard::pitchBeside(int columns, int rows) const {
    const int pitch = cursor() + columns + rows * kOctave;
    return pitch >= 0 && pitch <= kHighestPitch ? pitch : cursor();
}

juce::String NoteKeyboard::describe(int pitch) const {
    return noteText(pitch, true) + (isRoot(pitch)      ? ", root of the scale"
                                    : isInScale(pitch) ? ", in the scale"
                                                       : ", not in the scale");
}

void NoteKeyboard::paintPitches(juce::Graphics& g) const {
    for (const bool wantsBlack : {false, true})
        for (int pitch = firstPitch_; pitch < firstPitch_ + kNumKeys; ++pitch)
            if (isBlack(pitch) == wantsBlack && !areaOf(pitch).isEmpty())
                paintKey(g, pitch);
}

void NoteKeyboard::paintKey(juce::Graphics& g, int pitch) const {
    const bool isDark = isBlack(pitch);
    const auto area = areaOf(pitch).reduced(0.5f, 0.0f);
    g.setColour(hasNote(pitch) ? accentColour() : isDark ? theme::field : theme::code);
    g.fillRoundedRectangle(area, theme::radiusS);
    g.setColour(isDark ? theme::panel : theme::line);
    g.drawRoundedRectangle(area, theme::radiusS, 1.0f);

    const bool hasLightKey = hasNote(pitch) || !isDark;
    g.setColour(hasLightKey ? theme::onLight : theme::text);
    auto lower = area.withTrimmedBottom(isDark ? 2.0f : 1.0f);
    const auto nameArea = isDark ? juce::Rectangle<float>() : lower.removeFromBottom(kNameHeight);
    lower.removeFromBottom(isDark ? 0.0f : 1.0f);
    const bool hasName = pitch % kOctave == 0;
    if (hasName) {
        g.setFont(theme::font(theme::typeTiny, true));
        g.drawFittedText(noteText(pitch, true), nameArea.toNearestInt(), juce::Justification::centred, 1,
                         0.8f);
    }
    // Some slot colours are as bright as a white key, and colour is never the only signal (U6).
    if (hasNote(pitch) && !isDark) {
        const auto framed = hasName ? area.withBottom(nameArea.getY()) : area;
        g.drawRoundedRectangle(framed.reduced(1.0f + kNoteFrame * 0.5f), theme::radiusS, kNoteFrame);
        if (hasName)
            lower.removeFromBottom(kNoteFrame + 2.0f);
    }
    const auto mark = lower.removeFromBottom(kMarkSize).withSizeKeepingCentre(kMarkSize, kMarkSize);
    if (isRoot(pitch))
        g.drawEllipse(mark.expanded(0.5f), 1.5f);
    else if (isInScale(pitch))
        g.fillEllipse(mark.reduced(1.0f));
}

// --- drums ---

DrumList::DrumList() {
    setTooltip("Click a drum to add a note, or to remove it.");
    setDrums({});
}

void DrumList::setDrums(const std::vector<int>& drums) {
    constexpr std::size_t kMaxPitches = kColumns * kMaxRows;
    std::vector<int> pitches;
    for (const Drum& drum : kDrums)
        pitches.push_back(drum.pitch);
    for (const int pitch : drums)
        if (pitches.size() < kMaxPitches && std::find(pitches.begin(), pitches.end(), pitch) == pitches.end())
            pitches.push_back(pitch);
    if (pitches == pitches_)
        return;
    pitches_ = std::move(pitches);
    showPitch(cursor());
    repaint();
}

/// The cursor is always on a drum of the list.
void DrumList::showPitch(int pitch) {
    NotePicker::showPitch(indexOf(pitch) >= 0 ? pitch : pitches_.front());
}

int DrumList::indexOf(int pitch) const {
    const auto found = std::find(pitches_.begin(), pitches_.end(), pitch);
    return found != pitches_.end() ? static_cast<int>(found - pitches_.begin()) : -1;
}

int DrumList::numRows() const {
    return (static_cast<int>(pitches_.size()) + kColumns - 1) / kColumns;
}

juce::Rectangle<float> DrumList::areaOf(int pitch) const {
    const int index = indexOf(pitch);
    if (index < 0)
        return {};
    const float width = static_cast<float>(getWidth()) / kColumns;
    const float height = static_cast<float>(getHeight()) / static_cast<float>(numRows());
    const auto left = static_cast<float>(index % kColumns) * width;
    return {left, static_cast<float>(index / kColumns) * height, width, height};
}

int DrumList::pitchAt(juce::Point<float> place) const {
    const auto found = std::find_if(pitches_.begin(), pitches_.end(),
                                    [&](int pitch) { return areaOf(pitch).contains(place); });
    return found != pitches_.end() ? *found : -1;
}

int DrumList::pitchBeside(int columns, int rows) const {
    const int index = indexOf(cursor()) + columns - rows * kColumns;
    const bool exists = index >= 0 && index < static_cast<int>(pitches_.size());
    return exists ? pitches_[static_cast<std::size_t>(index)] : cursor();
}

juce::String DrumList::describe(int pitch) const {
    return noteText(pitch, false);
}

void DrumList::paintPitches(juce::Graphics& g) const {
    g.setFont(theme::font(theme::typeTiny, true));
    for (const int pitch : pitches_) {
        const auto area = areaOf(pitch).reduced(1.0f);
        g.setColour(hasNote(pitch) ? accentColour() : theme::button);
        g.fillRoundedRectangle(area, theme::radiusS);
        g.setColour(theme::line);
        g.drawRoundedRectangle(area, theme::radiusS, 1.0f);
        g.setColour(hasNote(pitch) ? theme::onLight : theme::text);
        g.drawFittedText(noteText(pitch, false), area.toNearestInt(), juce::Justification::centred, 1, 0.75f);
    }
}

} // namespace octet
