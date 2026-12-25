// The controls that add notes to a step and remove them: a keyboard for a part with pitches, and a list of
// drums for the others (F6).
#pragma once
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace octet {

/// The arrow keys move a cursor from pitch to pitch, and Return has the effect of a click.
class NotePicker : public juce::Component, public juce::SettableTooltipClient {
public:
    NotePicker();

    std::function<void(int pitch)> onPitch;

    void setAccentColour(juce::Colour);
    /// The notes of the step.
    void setNotes(const std::vector<Note>&);
    /// Moves the cursor to this pitch.
    virtual void showPitch(int pitch);

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /// The pitch that the Return key changes.
    int cursor() const noexcept { return cursor_; }
    bool hasNote(int pitch) const;
    juce::Colour accentColour() const noexcept { return accent_; }

    virtual void paintPitches(juce::Graphics&) const = 0;
    /// Empty if the picker does not show the pitch.
    virtual juce::Rectangle<float> areaOf(int pitch) const = 0;
    /// -1: there is no pitch at this place.
    virtual int pitchAt(juce::Point<float>) const = 0;
    /// The pitch after a step to the left or the right (`columns`), and up or down (`rows`, up is positive).
    virtual int pitchBeside(int columns, int rows) const = 0;
    virtual juce::String describe(int pitch) const = 0;

private:
    void change(int pitch);
    void announce();

    int cursor_ = 60;
    int pressedPitch_ = -1;
    std::vector<int> notes_;
    juce::Colour accent_;
};

/// Two octaves. Each note of the scale has a dot, and the root has a ring.
class NoteKeyboard final : public NotePicker {
public:
    static constexpr int kNumKeys = 24;

    NoteKeyboard();
    void setScale(const Scale&);
    /// Also shows the octave of the pitch, if it is not in one of the two octaves.
    void showPitch(int pitch) override;
    void moveOctaves(int octaves);

private:
    void paintPitches(juce::Graphics&) const override;
    juce::Rectangle<float> areaOf(int pitch) const override;
    int pitchAt(juce::Point<float>) const override;
    int pitchBeside(int columns, int rows) const override;
    juce::String describe(int pitch) const override;

    void paintKey(juce::Graphics&, int pitch) const;
    bool isInScale(int pitch) const;
    bool isRoot(int pitch) const;

    int firstPitch_ = 48; // always a C
    Scale scale_;
};

/// The usual drums, then the other drum numbers of the part.
class DrumList final : public NotePicker {
public:
    static constexpr int kColumns = 6;
    static constexpr int kMaxRows = 3;

    DrumList();
    /// The drum numbers of the part.
    void setDrums(const std::vector<int>&);
    void showPitch(int pitch) override;

private:
    void paintPitches(juce::Graphics&) const override;
    juce::Rectangle<float> areaOf(int pitch) const override;
    int pitchAt(juce::Point<float>) const override;
    int pitchBeside(int columns, int rows) const override;
    juce::String describe(int pitch) const override;

    /// The place in the list, or -1.
    int indexOf(int pitch) const;
    int numRows() const;

    std::vector<int> pitches_;
};

} // namespace octet
