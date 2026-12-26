// The step sequencer with its first track, for the tests of F6. The tests send the events of the mouse and
// the keyboard directly to the components.
#pragma once
#include "EditorTestSupport.h"
#include "ui/StepText.h"

namespace octet::test {

inline constexpr auto kCommand = juce::ModifierKeys::commandModifier;
inline const juce::KeyPress kUndo('z', kCommand, 0);
inline const juce::KeyPress kRedo('z', kCommand | juce::ModifierKeys::shiftModifier, 0);

inline Note note(int step, int pitch = 60, double velocity = 0.8) {
    return {step * 0.25, 0.25, pitch, velocity};
}

inline StepSettings shiftOf(int step, double shift) {
    StepSettings settings;
    settings.step = step;
    settings.shift = shift;
    return settings;
}

/// An editor whose first track has the notes of the test.
struct Sequencer : OpenEditor {
    explicit Sequencer(std::vector<Note> notes = {}, int steps = 16, int sessionBars = 4) {
        change([&](Session& session) {
            session.bars = sessionBars;
            Part& first = session.tracks[0].versions[0].part;
            first.pitched = true;
            first.scale = session.scale;
            first.notes = std::move(notes);
            first.steps = steps;
            first.bars = (steps + kStepsPerBar - 1) / kStepsPerBar;
        });
    }
    /// The session of the host changes, as after Open.
    template <typename Change> void change(Change&& action) {
        auto session = this->session();
        action(session);
        setState(saveSession(session));
        waitUntilIdle();
    }

    StepSequencer& sequencer() { return *findAll<StepSequencer>(editor).front(); }
    SequencerStrip& strip() { return *findAll<SequencerStrip>(editor).front(); }
    PageStrip& pages() { return *findAll<PageStrip>(editor).front(); }
    StepCountControl& playedSteps() { return *findAll<StepCountControl>(editor).front(); }
    juce::ComboBox& allSteps() { return *findAll<juce::ComboBox>(sequencer()).front(); }
    TrackActions& actions() { return dynamic_cast<PluginEditor&>(editor).actions(); }
    int selected() { return actions().selectedStep(); }
    Part part(std::size_t track = 0) const { return session().tracks[track].current()->part; }

    /// The middle of a step of the shown page.
    juce::Point<float> middleOf(int cell) {
        return {(static_cast<float>(cell) + 0.5f) * static_cast<float>(strip().getWidth()) / 16.0f, 20.0f};
    }
    void clickStep(int cell) {
        const auto place = middleOf(cell);
        strip().mouseDown(mouseAt(strip(), place, place));
        strip().mouseUp(mouseAt(strip(), place, place));
        update();
    }
    void press(int from) { strip().mouseDown(mouseAt(strip(), middleOf(from), middleOf(from))); }
    void moveTo(int from, juce::Point<float> to) {
        strip().mouseDrag(mouseAt(strip(), to, middleOf(from)));
    }
    void release(int from, juce::Point<float> at) {
        strip().mouseUp(mouseAt(strip(), at, middleOf(from)));
        update();
    }
    void drag(int from, int to) {
        press(from);
        moveTo(from, middleOf(to));
        release(from, middleOf(to));
    }
    void clickPage(int page) {
        auto& all = pages();
        const float width = static_cast<float>(all.getWidth()) / static_cast<float>(part().bars);
        const juce::Point<float> place((static_cast<float>(page) + 0.5f) * width, 5.0f);
        all.mouseUp(mouseAt(all, place, place));
        update();
    }
    bool key(int code, int modifiers = 0) {
        const bool isUsed = pressKey(strip(), juce::KeyPress(code, modifiers, 0));
        update();
        return isUsed;
    }
    bool press(const juce::KeyPress& shortcut) {
        const bool isUsed = pressKey(strip(), shortcut);
        update();
        return isUsed;
    }
    /// The state of the step at the cursor, as a screen reader gets it.
    juce::String title() { return strip().createAccessibilityHandler()->getTitle(); }
    /// The state of the shown page. The cursor of the strip goes there, but the page does not change.
    juce::String shownPage() {
        auto& all = pages();
        const auto textAtCursor = [&] {
            return all.createAccessibilityHandler()->getTitle().fromFirstOccurrenceOf("page ", true, false);
        };
        for (int i = 0; i < kMaxPages; ++i)
            all.keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
        for (int i = 0; i < kMaxPages && !textAtCursor().contains("shown"); ++i)
            all.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        return textAtCursor();
    }
    /// Moves the song to this step.
    void playAt(double step) {
        if (!isPrepared_) {
            usePlayHead();
            prepare();
        }
        isPrepared_ = true;
        head.position.setPpqPosition(step / 4.0);
        playOneBlock();
        update();
    }
    /// The view that the next update of the interface gets.
    SessionView sessionView() {
        SessionView view;
        const auto model = processor->connection().view();
        processor->gate().edit(
            [&](const SessionController& c) { view = makeSessionView(c, actions().selected(), model); });
        return view;
    }
    SequencerView view() { return sessionView().sequencer; }
    std::vector<int> stepsWithNotes(std::size_t track = 0) const {
        std::vector<int> steps;
        const Part current = part(track);
        for (const Note& n : current.notes)
            steps.push_back(stepOf(current, n));
        return steps;
    }

private:
    static constexpr int kMaxPages = 8;
    bool isPrepared_ = false;
};

/// One event of the wheel. A trackpad sends about 60 each second.
inline void scroll(ValueControl& control, float pixels, int count = 1) {
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = pixels * 0.5f / 256.0f; // as JUCE on macOS
    wheel.isSmooth = true;
    for (int i = 0; i < count; ++i)
        control.mouseWheelMove(mouseAt(control, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
}
/// After this time, the next event of the wheel is a new movement.
inline void waitForWheelPause() {
    runMessages(0.7);
}

inline juce::MemoryBlock pictureOf(juce::Component& component) {
    juce::MemoryOutputStream png;
    juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds()),
                                              png);
    return png.getMemoryBlock();
}

} // namespace octet::test
