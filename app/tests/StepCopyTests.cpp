// Copy and paste of a step with Command+C and Command+V (F6), without a window on the screen.
#include "FakeWindow.h"
#include "SequencerTestSupport.h"
#include <algorithm>
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

const juce::KeyPress kCopy('c', kCommand, 0);
const juce::KeyPress kPaste('v', kCommand, 0);

struct Copier : Sequencer {
    explicit Copier(std::vector<Note> notes, int steps = 16) : Sequencer(std::move(notes), steps) {
        actions().onAnnounce = [this](const juce::String& text) { announced.add(text); };
    }
    /// The page "Step" or, without a selected step, a place that is not in the sequencer.
    bool pressInPanel(const juce::KeyPress& key) {
        const bool isUsed = pressKey(*findAll<StepPage>(editor).front(), key);
        update();
        return isUsed;
    }
    void changePart(std::size_t track, const std::function<void(Part&)>& action) {
        change([&](Session& session) { action(session.tracks[track].versions[0].part); });
    }
    void selectTrack(std::size_t track) {
        actions().select(session().tracks[track].id);
        update();
    }
    void selectStep(int step) {
        actions().selectStep(step);
        update();
    }

    juce::StringArray announced; // what a screen reader says
};

/// A step value for the first knob.
StepSettings valueOf(int step, const Part& part) {
    StepSettings settings = shiftOf(step, 0.25);
    settings.values[0] = part.knobs[0].max;
    return settings;
}

} // namespace

TEST_CASE("Command+C and Command+V copy the step at the cursor while the steps have the focus") { // F6
    Copier s({note(2, 60, 0.4), note(2, 63), note(9, 72)});
    s.changePart(0, [](Part& part) {
        part.mutedSteps = {2};
        part.stepSettings = {valueOf(2, part)};
    });
    const Part before = s.part();
    s.clickStep(2);
    s.key(juce::KeyPress::escapeKey); // the cursor stays
    s.log.clear();
    CHECK(s.press(kCopy));
    CHECK(s.selected() == -1);
    CHECK(s.part() == before);
    CHECK(s.log.projectChanges == 0); // a copy does not change the project (H6)

    s.strip().mouseDown(mouseAt(s.strip(), s.middleOf(9), s.middleOf(9))); // only the cursor moves
    s.strip().cancelDrag();
    CHECK(s.press(kPaste));
    CHECK(s.selected() == 9);
    CHECK(s.stepsWithNotes() == std::vector<int>{2, 2, 9, 9});
    CHECK(s.part().notes[2] == note(9, 60, 0.4));
    CHECK(s.part().mutedSteps == std::vector<int>{2, 9});
    CHECK(s.part().stepSettings == std::vector<StepSettings>{valueOf(2, before), valueOf(9, before)});
    CHECK(s.log.projectChanges == 1);
    CHECK(s.processor->notice().isEmpty());
    CHECK(s.announced.joinIntoString("|") == "Step 3 copied.|Step 10 pasted."); // U6

    CHECK(s.press(kUndo)); // one undo for the complete paste
    CHECK(s.part() == before);
}

TEST_CASE("In all other places the keys act on the selected step") { // F6
    Copier s({note(2, 50), note(5, 60)});
    s.clickStep(5); // the cursor is there
    s.selectStep(2);
    REQUIRE(s.title().contains("step 3, "));
    CHECK(s.pressInPanel(kCopy));
    s.selectStep(7);
    CHECK(s.pressInPanel(kPaste));
    CHECK(s.stepsWithNotes() == std::vector<int>{2, 5, 7});
    CHECK(s.part().notes.back().pitch == 50);
    SECTION("also while the sequencer is hidden") {
        click(s.editor, "Hide sequencer");
        s.selectStep(9);
        CHECK(s.pressInPanel(kPaste));
        CHECK(s.stepsWithNotes() == std::vector<int>{2, 5, 7, 9});
    }
    SECTION("also on a pad") {
        s.selectStep(9);
        CHECK(pressKey(padOf(s.editor, s.session().tracks[0].id), kPaste));
        CHECK(s.stepsWithNotes() == std::vector<int>{2, 5, 7, 9});
    }
    SECTION("the user can paste the copy many times") {
        for (const int step : {8, 9, 10}) {
            s.selectStep(step);
            CHECK(s.pressInPanel(kPaste));
        }
        CHECK(s.stepsWithNotes() == std::vector<int>{2, 5, 7, 8, 9, 10});
    }
}

TEST_CASE("Without a selected step the host gets the keys, but not from the steps") { // F6
    Copier s({note(2)});
    const Part before = s.part();
    CHECK_FALSE(s.pressInPanel(kCopy));
    CHECK_FALSE(s.pressInPanel(kPaste));
    CHECK(s.press(kPaste)); // the steps have the focus, but there is no copy
    CHECK(s.selected() == -1);
    CHECK(s.part() == before);
    CHECK(s.announced.isEmpty());
    s.selectStep(4);
    CHECK(s.pressInPanel(kPaste)); // the same with a selected step
    CHECK(s.part() == before);
    CHECK(s.announced.isEmpty());
    CHECK_FALSE(s.pressInPanel(juce::KeyPress('c', kCommand | juce::ModifierKeys::shiftModifier, 0)));
    CHECK_FALSE(s.press(juce::KeyPress('v', kCommand | juce::ModifierKeys::altModifier, 0)));
}

TEST_CASE("In a text field the keys act only on its text") { // F6
    Copier s({note(2, 50), note(5)});
    s.clickStep(2);
    REQUIRE(s.press(kCopy));
    s.selectStep(5);
    const Part before = s.part();
    s.announced.clear();
    FakeWindow window(s.editor);
    window.activate();
    auto& shift = *findAll<Fader>(*findAll<StepPage>(s.editor).front()).front();
    shift.showValueEditor();
    auto& field = *findAll<juce::TextEditor>(shift).front();
    REQUIRE(field.hasKeyboardFocus(true));
    CHECK(s.editor.keyPressed(kCopy)); // also if the field does not use the key itself
    CHECK(s.editor.keyPressed(kPaste));
    s.update();
    CHECK(s.part() == before);
    CHECK(s.announced.isEmpty());

    field.onEscapeKey();
    window.press('v', kCommand); // the slider has the focus now
    CHECK(s.part().notes.back().pitch == 50);
    CHECK(s.announced.joinIntoString("|") == "Step 6 pasted.");
}

TEST_CASE("The release of the button after a paste is not a click") { // F6
    Copier s({note(2, 50)});
    s.clickStep(2);
    s.press(kCopy);
    const int target = GENERATE(6, 2); // an empty step, and the source: this paste changes nothing
    CAPTURE(target);
    const bool isInPanel = GENERATE(false, true);
    CAPTURE(isInPanel);
    s.selectStep(isInPanel ? target : 9);
    s.press(target);
    CHECK((isInPanel ? s.pressInPanel(kPaste) : s.press(kPaste)));
    const Part pasted = s.part();
    CHECK(pasted.notes.back() == note(target, 50));
    SECTION("at the same place") { s.release(target, s.middleOf(target)); }
    SECTION("at a different step") {
        s.moveTo(target, s.middleOf(12));
        s.release(target, s.middleOf(12));
    }
    CHECK(s.part() == pasted); // no mute and no new place
    CHECK(s.selected() == target);
    s.clickStep(target); // the next click works again
    CHECK(s.part().mutedSteps == std::vector<int>{target});
}

TEST_CASE("Command+V without a copy does not end a press") { // F6
    Copier s({});
    s.press(6);
    CHECK(s.press(kPaste));
    s.release(6, s.middleOf(6));
    CHECK(s.stepsWithNotes() == std::vector<int>{6});
}

TEST_CASE("The keys work with the focus in the steps and on the page Step") { // F6, U6
    Copier s({note(2, 50)});
    s.clickStep(2);
    FakeWindow window(s.editor);
    window.activate();
    s.strip().grabKeyboardFocus();
    window.press('c', kCommand);
    window.press(juce::KeyPress::rightKey);
    window.press('v', kCommand);
    CHECK(s.stepsWithNotes() == std::vector<int>{2, 3});
    findAll<NoteKeyboard>(s.editor).front()->grabKeyboardFocus();
    s.selectStep(6);
    window.press('v', kCommand);
    CHECK(s.stepsWithNotes() == std::vector<int>{2, 3, 6});
}

TEST_CASE("The user can copy a step after the end, but it is not a target") { // F6
    Copier s({note(3, 50), note(14, 70)}, 12);
    s.clickStep(14);
    CHECK(s.press(kCopy));
    s.clickStep(3);
    CHECK(s.press(kPaste));
    CHECK(s.stepsWithNotes() == std::vector<int>{3, 14});
    CHECK(s.part().notes[0].pitch == 70);
    const Part before = s.part();
    s.clickStep(13);
    s.announced.clear();
    CHECK(s.press(kPaste));
    CHECK(s.pressInPanel(kPaste));
    CHECK(s.part() == before);
    CHECK(s.announced.isEmpty());
}

TEST_CASE("A step goes to a different page") { // F6
    Copier s({note(3, 50)}, 32);
    s.clickStep(3);
    s.press(kCopy);
    s.clickPage(1);
    s.clickStep(6);
    CHECK(s.press(kPaste));
    CHECK(s.selected() == 22);
    CHECK(s.part().notes.back() == note(22, 50));
    CHECK(s.announced.joinIntoString("|") == "Step 4 copied.|Step 23 pasted.");
}

TEST_CASE("A paste on the same step makes no change for undo") { // F6, H6
    Copier s({note(3)});
    s.clickStep(3);
    s.press(kCopy);
    s.log.clear();
    CHECK(s.press(kPaste));
    CHECK(s.log.projectChanges == 0);
    CHECK_FALSE(s.press(kUndo));
}

TEST_CASE("A step goes to a different track, and undo selects this track") { // F6
    Copier s({note(3, 63)});
    const bool hasEqualKnobs = GENERATE(true, false);
    CAPTURE(hasEqualKnobs);
    s.change([&](Session& session) {
        Part& source = session.tracks[0].versions[0].part;
        source.stepSettings = {valueOf(3, source)};
        Part& target = session.tracks[1].versions[0].part;
        target.pitched = true;
        target.scale = {2, ScaleType::major}; // a different scale than the session
        target.notes = {note(0, 62)};
        target.mutedSteps.clear();
        target.stepSettings.clear();
        target.bars = 1;
        target.steps = 16;
        target.knobs = source.knobs;
        if (!hasEqualKnobs)
            target.knobs[0].label = "Other";
    });
    s.clickStep(3);
    s.press(kCopy);
    s.selectTrack(1);
    s.clickStep(8);
    s.press(kUndo); // without the note of the click
    const Part before = s.part(1);
    REQUIRE(before.notes.size() == 1);
    CHECK(s.press(kPaste));
    REQUIRE(s.stepsWithNotes(1) == std::vector<int>{0, 8});
    CHECK(s.view().steps[8].notes[0].pitch == 63); // the pitch that sounds
    StepSettings expected = valueOf(8, before);
    if (!hasEqualKnobs)
        expected.values = {};
    CHECK(s.part(1).stepSettings == std::vector<StepSettings>{expected});
    CHECK(s.processor->notice() ==
          (hasEqualKnobs ? ""
                         : "The step is pasted without its knob values, because this track has different "
                           "knobs."));
    s.selectTrack(0);
    CHECK(s.press(kUndo));
    CHECK(s.actions().selected() == s.session().tracks[1].id);
    CHECK(s.part(1) == before);
}

TEST_CASE("A pasted note moves with a new scale as its source") { // F6, T5
    Copier s({note(2, 62)});
    const auto setScale = [&](const Scale& scale) {
        s.processor->editSession([&](SessionController& c) { c.setScale(scale); });
        s.update();
    };
    const Scale ofPart = s.session().scale;
    REQUIRE(ofPart == Scale{0, ScaleType::minor});
    setScale({0, ScaleType::minorPentatonic}); // 62 has the same sound as a different note
    s.clickStep(2);
    s.press(kCopy);
    setScale(ofPart);
    s.selectStep(5);
    CHECK(s.press(kPaste));
    const auto steps = s.view().steps;
    REQUIRE(steps[5].notes.size() == 1);
    CHECK(steps[2].notes[0].pitch == 62);
    CHECK(steps[5].notes[0].pitch == 62);
}

TEST_CASE("Notes with pitches do not go to a track with drums, and the notice tells it") { // F6
    Copier s({note(3, 63)});
    s.changePart(1, [](Part& part) {
        part.pitched = false;
        part.notes = {note(0, 36), note(6, 38)};
        part.bars = 1;
        part.steps = 16;
    });
    s.clickStep(3);
    s.press(kCopy);
    s.selectTrack(1);
    s.clickStep(6);
    s.key(juce::KeyPress::escapeKey);
    const Session before = s.session();
    s.log.clear();
    s.announced.clear();
    CHECK(s.press(kPaste));
    CHECK(s.session() == before);
    CHECK(s.selected() == -1); // nothing changes
    CHECK(s.log.projectChanges == 0);
    CHECK(s.announced.isEmpty());
    CHECK(s.processor->notice() ==
          "This step does not fit here. One track plays pitches, and the other one plays drums.");
}

TEST_CASE("The notice about a refused edit goes away after the next edit") { // F6
    Copier s({note(3, 63), note(5, 60)});
    s.changePart(1, [](Part& part) {
        part.pitched = false;
        part.notes = {note(0, 36)};
        part.bars = 1;
        part.steps = 16;
    });
    s.selectTrack(1);
    s.clickStep(0);
    s.press(kCopy);
    s.selectTrack(0);
    s.clickStep(3);
    REQUIRE(s.press(kPaste));
    REQUIRE(s.processor->notice().startsWith("This step does not fit here."));
    juce::String expected;
    if (GENERATE(false, true))
        s.processor->setNotice(expected = "A newer message.");
    s.clickStep(5);
    s.press(kCopy);
    s.clickStep(3);
    REQUIRE(s.press(kPaste));
    CHECK(s.view().steps[3].notes[0].pitch == 60);
    CHECK(s.processor->notice() == expected);
}

TEST_CASE("Undo, redo and a click on a pad also remove the notice about a refused edit") { // F6
    Copier s({note(3, 63), note(5, 60)});
    s.changePart(1, [](Part& part) {
        part.pitched = false;
        part.notes = {note(0, 36)};
        part.bars = 1;
        part.steps = 16;
    });
    s.clickStep(1); // a new note, so there is an edit to take back
    const bool isRedo = GENERATE(false, true);
    if (isRedo)
        s.press(kUndo);
    s.selectTrack(1);
    s.clickStep(0);
    s.press(kCopy);
    s.selectTrack(0);
    s.selectStep(3);
    REQUIRE(s.press(kPaste));
    REQUIRE(s.processor->notice().startsWith("This step does not fit here."));
    SECTION("undo or redo") {
        CHECK(s.press(isRedo ? kRedo : kUndo));
    }
    SECTION("a step of a pad") {
        TrackView view;
        s.processor->gate().edit([&](SessionController& c) {
            view = makeSessionView(c, 0, s.processor->connection().view()).tracks[0];
        });
        s.actions().toggleStep(view, 3);
    }
    CHECK(s.processor->notice().isEmpty());
}

TEST_CASE("The copy stays after a different version and a different session") { // F6
    Copier s({note(3, 63)});
    s.change([](Session& session) {
        auto& track = session.tracks[0];
        track.versions.push_back(track.versions[0]);
        track.versions.back().number = 2;
        track.versions.back().part.notes = {note(0, 40)};
    });
    s.clickStep(3);
    s.press(kCopy);
    SECTION("a version") {
        s.processor->editSession(
            [](SessionController& c) { c.selectVersion(c.session().tracks[0].id, 1); });
        s.waitUntilIdle();
        REQUIRE(s.session().tracks[0].current()->number == 2);
    }
    SECTION("a session") {
        s.changePart(0, [](Part& part) { part.notes = {note(0, 40)}; });
    }
    s.selectStep(5);
    CHECK(s.press(kPaste));
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 5});
    CHECK(s.part().notes.back().pitch == 63);
}

TEST_CASE("A copy or a paste before the update of the view does not use a different session") { // F6, H6
    Copier s({note(3, 63)});
    s.clickStep(3);
    s.press(kCopy);
    s.announced.clear();
    auto other = s.session();
    other.tracks[0].versions[0].part.notes = {note(3, 40)};
    s.setState(saveSession(other));
    const Session expected = s.session();
    CHECK(pressKey(s.strip(), kPaste)); // no timer ran after the new state
    CHECK(pressKey(s.strip(), kCopy));
    CHECK(s.session() == expected);
    CHECK(s.announced.isEmpty());
}
