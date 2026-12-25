#include "ui/NoteList.h"
#include "ui/NumberField.h"
#include "ui/StepText.h"
#include "ui/Theme.h"
#include "ui/TrackActions.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

constexpr int kRowHeight = theme::smallControlHeight + theme::spaceXs;
constexpr int kNameWidth = 58;
constexpr int kRemoveWidth = 54;
constexpr double kStepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
constexpr int kLowestPercent = 5;

/// A drag of the length stops at each quarter of a step, then at each step, and then at each beat.
std::vector<double> lengthStops() {
    constexpr double kQuarters = 4.0, kSteps = 16.0, kLongest = kMaxNoteBeats * kStepsPerBeat;
    std::vector<double> stops{kMinNoteBeats * kStepsPerBeat};
    for (double length = 0.25; length < kQuarters; length += 0.25)
        stops.push_back(length);
    for (double length = kQuarters; length < kSteps; length += 1.0)
        stops.push_back(length);
    for (double length = kSteps; length <= kLongest; length += kStepsPerBeat)
        stops.push_back(length);
    return stops;
}

/// "1 step", "0.25 steps" or "16 steps".
juce::String lengthText(double steps) {
    auto number = juce::String(steps, 2);
    while (number.endsWithChar('0'))
        number = number.dropLastCharacters(1);
    number = number.trimCharactersAtEnd(".");
    return number + (number == "1" ? " step" : " steps");
}

} // namespace

class NoteList::Row final : public juce::Component {
public:
    Row(NoteList& list, const Note& note, bool pitched) : list_(list) {
        velocity_.setRange(kLowestPercent, 100);
        velocity_.textForValue = [](double percent) {
            return juce::String(juce::roundToInt(percent)) + " %";
        };
        velocity_.setTooltip("Velocity. Drag, use the arrow keys, or click and type.");
        length_.setStops(lengthStops());
        length_.textForValue = lengthText;
        length_.setTooltip("Length of the note. Drag, use the arrow keys, or click and type.");
        connect(velocity_, [](Note& n, double percent) { n.velocity = percent / 100.0; });
        connect(length_, [](Note& n, double steps) { n.duration = steps / kStepsPerBeat; });
        remove_.setTooltip("Removes this note.");
        remove_.onClick = [this] {
            if (list_.onRemove)
                list_.onRemove(note_);
        };
        addAndMakeVisible(velocity_);
        addAndMakeVisible(length_);
        addAndMakeVisible(remove_);
        setNote(note, pitched, [](const Note&) { return false; });
    }

    ~Row() override { cancelInteraction(); } // the end of a drag uses both fields

    /// While the user moves a value, the row leads: it has the note of the last change. `exists` tells if
    /// the step still has this note. If not, a different edit changed it, for example an undo.
    template <typename Exists> void setNote(const Note& note, bool pitched, const Exists& exists) {
        const bool isSameNote = note.pitch == note_.pitch && note.start == note_.start;
        if (!isSameNote)
            cancelInteraction();
        if (!isMoving_ || !exists(note_))
            note_ = note;
        next_ = note;
        showNote();
        const auto text = noteText(note.pitch, pitched);
        if (std::exchange(name_, text) == text)
            return;
        velocity_.setTitle("Velocity of " + name_);
        length_.setTitle("Length of " + name_);
        remove_.setTitle("Remove " + name_);
        repaint();
    }
    void cancelInteraction() {
        velocity_.cancelInteraction();
        length_.cancelInteraction();
    }
    /// The next note comes to the same place, so a user of the keyboard can continue.
    void takeFocus() { remove_.grabKeyboardFocus(); }

    void paint(juce::Graphics& g) override {
        g.setColour(theme::text);
        g.setFont(theme::font(theme::typeSmall, true));
        g.drawFittedText(name_, getLocalBounds().removeFromLeft(kNameWidth), juce::Justification::centredLeft,
                         1, 0.8f);
    }
    void resized() override {
        auto area = getLocalBounds();
        area.removeFromLeft(kNameWidth);
        remove_.setBounds(area.removeFromRight(kRemoveWidth));
        area.removeFromRight(theme::spaceS);
        length_.setBounds(area.removeFromRight(area.getWidth() * 11 / 20));
        area.removeFromRight(theme::spaceS);
        velocity_.setBounds(area);
    }

private:
    void connect(NumberField& field, void (*change)(Note&, double)) {
        field.onGestureStart = [this] {
            gesture_ = TrackActions::newGesture();
            isMoving_ = true;
        };
        field.onValue = [this, change](double value) {
            Note wanted = note_;
            change(wanted, value);
            if (list_.onChange && list_.onChange(note_, wanted, gesture_))
                next_ = note_;
        };
        field.onGestureEnd = [this] {
            isMoving_ = false;
            note_ = next_;
            showNote(); // also if the last change was not possible
        };
    }
    void showNote() {
        velocity_.setValue(note_.velocity * 100.0);
        length_.setValue(note_.duration * kStepsPerBeat);
    }

    NoteList& list_;
    Note note_; // the name of the note for the next change
    Note next_; // the newest state: from the view, or from the last change if it is newer
    juce::String name_;
    std::uint64_t gesture_ = 0;
    bool isMoving_ = false;
    NumberField velocity_;
    NumberField length_;
    juce::TextButton remove_{"Remove"};
};

NoteList::NoteList() = default;
NoteList::~NoteList() = default;

void NoteList::setNotes(const std::vector<Note>& notes, bool pitched) {
    if (notes.size() < rows_.size()) {
        bool hadFocus = false;
        for (std::size_t i = notes.size(); i < rows_.size(); ++i)
            hadFocus |= rows_[i]->hasKeyboardFocus(true);
        if (hadFocus && !notes.empty())
            rows_[notes.size() - 1]->takeFocus();
    }
    if (notes.size() != rows_.size())
        cancelInteraction(); // the rows get different notes
    rows_.resize(std::min(rows_.size(), notes.size()));
    const auto exists = [&](const Note& note) {
        return std::find(notes.begin(), notes.end(), note) != notes.end();
    };
    for (std::size_t i = 0; i < notes.size(); ++i) {
        if (i < rows_.size()) {
            rows_[i]->setNote(notes[i], pitched, exists);
            continue;
        }
        rows_.push_back(std::make_unique<Row>(*this, notes[i], pitched));
        addAndMakeVisible(*rows_.back());
    }
    resized();
}

void NoteList::cancelInteraction() {
    for (auto& row : rows_)
        row->cancelInteraction();
}

int NoteList::preferredHeight() const {
    return static_cast<int>(rows_.size()) * kRowHeight;
}

void NoteList::resized() {
    auto area = getLocalBounds();
    for (auto& row : rows_)
        row->setBounds(area.removeFromTop(kRowHeight).withTrimmedBottom(theme::spaceXs));
}

} // namespace octet
