// The step sequencer below the pads (F6), without a window.
#include "FakeWindow.h"
#include "SequencerTestSupport.h"
#include <algorithm>
#include <catch2/generators/catch_generators.hpp>
#include <memory>

using namespace octet;
using namespace octet::test;

namespace {

StepSettings settingsWithValue(int step) {
    StepSettings settings = shiftOf(step, 0.0);
    settings.values[0] = 0.5;
    return settings;
}

} // namespace

// --- click ---

TEST_CASE("A click on an empty step selects it and adds a note") { // F6
    Sequencer s({note(0, 51), note(0, 55), note(4, 48)});
    s.clickStep(3);
    CHECK(s.selected() == 3);
    REQUIRE(s.stepsWithNotes() == std::vector<int>{0, 0, 3, 4});
    CHECK(s.part().notes[2] == Note{0.75, 0.25, 51, 0.8}); // the lowest note of the step before
}

TEST_CASE("One undo takes back the note and the mute that a click changed") { // F6
    Sequencer s({note(0)});
    s.change([](Session& session) { session.tracks[0].versions[0].part.mutedSteps = {3}; });
    const Part before = s.part();
    s.clickStep(3);
    CHECK(s.part().mutedSteps.empty());
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 3});
    CHECK(s.press(kUndo));
    CHECK(s.part() == before);
    CHECK(s.press(kRedo));
    CHECK(s.part().mutedSteps.empty());
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 3});
}

TEST_CASE("A click on a step with a note selects it, and the next click mutes it") { // F6, T8
    Sequencer s({note(2)});
    const Part before = s.part();
    s.log.clear();
    s.clickStep(2);
    CHECK(s.selected() == 2);
    CHECK(s.part() == before);
    CHECK(s.log.projectChanges == 0); // a selection does not change the project
    s.clickStep(2);
    CHECK(s.part().mutedSteps == std::vector<int>{2});
    CHECK(s.log.projectChanges == 1); // H6
    s.clickStep(2);
    CHECK(s.part() == before);
}

TEST_CASE("A step with only a setting gets no note from a click") { // F6
    Sequencer s({note(0)});
    s.change([](Session& session) {
        session.tracks[0].versions[0].part.stepSettings = {shiftOf(5, 0.25)};
    });
    s.clickStep(5);
    CHECK(s.selected() == 5);
    CHECK(s.stepsWithNotes() == std::vector<int>{0});
    s.clickStep(5);
    CHECK(s.stepsWithNotes() == std::vector<int>{0});
    CHECK(s.part().mutedSteps == std::vector<int>{5});
}

TEST_CASE("A click on a step after the end only selects it") { // F6
    Sequencer s({note(0), note(13)}, 12);
    const Part before = s.part();
    for (const int step : {12, 13, 13}) {
        s.clickStep(step);
        CHECK(s.selected() == step);
        CHECK(s.part() == before);
    }
}

TEST_CASE("Two clicks before the next update of the interface do not add two notes") { // F6
    Sequencer s;
    const auto place = s.middleOf(6);
    for (int i = 0; i < 2; ++i) {
        s.strip().mouseDown(mouseAt(s.strip(), place, place));
        s.strip().mouseUp(mouseAt(s.strip(), place, place));
    }
    CHECK(s.stepsWithNotes() == std::vector<int>{6});
    CHECK(s.part().mutedSteps == std::vector<int>{6});
}

TEST_CASE("A new note gets the pitch that the user set last in this track") { // F6
    Sequencer s({note(0, 48), note(6, 51)});
    s.actions().rememberPitch(s.view(), 67);
    s.clickStep(4);
    CHECK(s.part().notes[1].pitch == 67);
    s.processor->editSession([](SessionController& c) { c.setScale({2, c.session().scale.type}); });
    s.update();
    s.clickStep(8); // the pitch moves with the scale (T5)
    CHECK(s.part().notes.back().pitch == 69);
    Part drums = s.part();
    drums.pitched = false;
    drums.notes = {note(0, 36)};
    s.processor->editSession(
        [&](SessionController& c) { c.importPart(c.session().tracks[0].id, writePart(drums, "")); });
    s.waitUntilIdle();
    REQUIRE_FALSE(s.part().pitched);
    s.clickStep(12);
    CHECK(s.part().notes.back().pitch == 36); // a pitch is not a drum
}

TEST_CASE("A different session forgets the pitch and the selected step") { // F6
    Sequencer s({note(0, 48)});
    s.clickStep(4);
    s.actions().rememberPitch(s.view(), 84);
    s.change([](Session& session) { // its first track has the same id and the same version
        session.tracks[0].versions[0].part.notes = {note(0, 40)};
    });
    CHECK(s.selected() == -1);
    s.clickStep(9);
    CHECK(s.part().notes.back().pitch == 40);
}

TEST_CASE("Note 401 does not get into the track, and the notice tells it") { // F6
    std::vector<Note> notes;
    for (int i = 0; i < 400; ++i)
        notes.push_back(note(i * 14 / 400, 30 + i % 60));
    Sequencer s(notes);
    s.change([](Session& session) { session.tracks[0].versions[0].part.mutedSteps = {15}; });
    const Part before = s.part();
    s.log.clear();
    s.clickStep(15);
    CHECK(s.part() == before); // also the mute stays
    CHECK(s.processor->notice() ==
          "A track can have 400 notes at most. Remove a note, then add the new one.");
    CHECK(s.log.projectChanges == 0);
}

// --- keys ---

TEST_CASE("The arrow keys select the next step, also on the next page, and add no note") { // F6, U6
    Sequencer s({note(14)}, 32);
    const Part before = s.part();
    s.clickStep(14);
    CHECK(s.key(juce::KeyPress::rightKey));
    CHECK(s.selected() == 15);
    CHECK(s.key(juce::KeyPress::rightKey));
    CHECK(s.selected() == 16);
    CHECK(s.shownPage().startsWith("page 2"));
    CHECK(s.title().contains("step 17, page 2"));
    CHECK(s.key(juce::KeyPress::leftKey));
    CHECK(s.selected() == 15);
    CHECK(s.shownPage().startsWith("page 1"));
    CHECK(s.part() == before);
}

TEST_CASE("The arrow keys stop at both ends of the track") { // F6
    Sequencer s({note(0), note(15)});
    s.clickStep(0);
    CHECK(s.key(juce::KeyPress::leftKey)); // the host does not get it
    CHECK(s.selected() == 0);
    s.clickStep(15);
    CHECK(s.key(juce::KeyPress::rightKey));
    CHECK(s.selected() == 15);
}

TEST_CASE("Return does the same as a click") { // F6, U6
    Sequencer s({note(4)});
    s.clickStep(4);
    s.key(juce::KeyPress::rightKey);
    s.key(juce::KeyPress::returnKey);
    CHECK(s.stepsWithNotes() == std::vector<int>{4, 5});
    s.key(juce::KeyPress::returnKey);
    CHECK(s.part().mutedSteps == std::vector<int>{5});
}

TEST_CASE("Delete removes the notes of the step and keeps the rest") { // F6
    const int code = GENERATE(juce::KeyPress::deleteKey, juce::KeyPress::backspaceKey);
    Sequencer s({note(2, 60), note(2, 63), note(3)});
    s.change([](Session& session) {
        auto& part = session.tracks[0].versions[0].part;
        part.stepSettings = {shiftOf(2, 0.25)};
        part.mutedSteps = {2};
    });
    s.clickStep(2);
    CHECK(s.key(code));
    CHECK(s.stepsWithNotes() == std::vector<int>{3});
    CHECK(s.part().stepSettings == std::vector<StepSettings>{shiftOf(2, 0.25)});
    CHECK(s.part().mutedSteps == std::vector<int>{2});
    CHECK(s.selected() == 2);
    CHECK(s.key(code)); // the host must not get it, because it would remove something of the project
}

TEST_CASE("A click on a selected step that became empty adds a note") { // F6
    Sequencer s({note(2)});
    s.clickStep(2);
    s.key(juce::KeyPress::deleteKey);
    REQUIRE(s.stepsWithNotes().empty());
    s.clickStep(2);
    CHECK(s.stepsWithNotes() == std::vector<int>{2});
    CHECK(s.part().mutedSteps.empty());
}

TEST_CASE("Escape ends the selection, and then the host can use it") { // F6
    Sequencer s({note(2)});
    s.clickStep(2);
    CHECK(s.key(juce::KeyPress::escapeKey));
    CHECK(s.selected() == -1);
    CHECK_FALSE(s.key(juce::KeyPress::escapeKey));
}

TEST_CASE("Command and an arrow key move the step, also to the next page") { // F6
    Sequencer s({note(15, 50), note(16, 70)}, 32);
    s.clickStep(15);
    CHECK(s.key(juce::KeyPress::rightKey, kCommand));
    CHECK(s.selected() == 16);
    CHECK(s.shownPage().startsWith("page 2"));
    REQUIRE(s.stepsWithNotes() == std::vector<int>{15, 16});
    CHECK(s.part().notes[0].pitch == 70); // both steps exchange their places
    CHECK(s.part().notes[1].pitch == 50);
    CHECK(s.key(juce::KeyPress::rightKey, kCommand));
    CHECK(s.stepsWithNotes() == std::vector<int>{15, 17});
    CHECK(s.key(juce::KeyPress::leftKey, kCommand));
    CHECK(s.stepsWithNotes() == std::vector<int>{15, 16});
}

TEST_CASE("A step does not move after the end of the track") { // F6
    Sequencer s({note(11), note(14)}, 12);
    const Part before = s.part();
    s.clickStep(11);
    CHECK(s.key(juce::KeyPress::rightKey, kCommand));
    s.drag(11, 13);
    CHECK(s.part() == before);
    CHECK(s.selected() == 11);
    s.drag(14, 3); // the way back into the track is possible
    CHECK(s.stepsWithNotes() == std::vector<int>{3, 11});
}

TEST_CASE("The page keys show a page and turn Follow off") { // F6
    Sequencer s({note(0)}, 48);
    auto& follow = *findButton(s.editor, "Follow the playing page");
    REQUIRE(follow.getToggleState());
    CHECK(s.key(juce::KeyPress::pageDownKey));
    CHECK(s.shownPage().startsWith("page 2"));
    CHECK_FALSE(follow.getToggleState());
    s.key(juce::KeyPress::pageDownKey);
    s.key(juce::KeyPress::pageDownKey);
    CHECK(s.shownPage().startsWith("page 3"));
    s.key(juce::KeyPress::pageUpKey);
    CHECK(s.shownPage().startsWith("page 2"));
}

TEST_CASE("The transport and the host get the other keys") { // F6
    Sequencer s({note(0)});
    s.clickStep(0);
    CHECK_FALSE(s.key(juce::KeyPress::spaceKey));
    CHECK_FALSE(s.key('d', kCommand));
    CHECK(s.session().tracks.size() == 4);
}

// --- drag ---

TEST_CASE("A drag moves a step with its mute and its settings") { // F6
    Sequencer s({note(1, 60), note(1, 63)});
    s.change([](Session& session) {
        auto& part = session.tracks[0].versions[0].part;
        part.mutedSteps = {1};
        part.stepSettings = {shiftOf(1, 0.25)};
    });
    s.drag(1, 9);
    CHECK(s.stepsWithNotes() == std::vector<int>{9, 9});
    CHECK(s.part().mutedSteps == std::vector<int>{9});
    CHECK(s.part().stepSettings == std::vector<StepSettings>{shiftOf(9, 0.25)});
    CHECK(s.selected() == 9);
}

TEST_CASE("A drag onto a step with content exchanges both steps") { // F6
    Sequencer s({note(1, 60), note(5, 72)});
    s.change([](Session& session) { session.tracks[0].versions[0].part.mutedSteps = {5}; });
    const Part before = s.part();
    s.drag(1, 5);
    REQUIRE(s.stepsWithNotes() == std::vector<int>{1, 5});
    CHECK(s.part().notes[0].pitch == 72);
    CHECK(s.part().notes[1].pitch == 60);
    CHECK(s.part().mutedSteps == std::vector<int>{1});
    CHECK(s.press(kUndo));
    CHECK(s.part() == before);
}

TEST_CASE("A drag that ends at no other step changes nothing") { // F6
    Sequencer s({note(1), note(5, 72)});
    const Part before = s.part();
    s.press(1);
    s.moveTo(1, s.middleOf(5));
    SECTION("outside of the steps") {
        const juce::Point<float> outside(s.middleOf(5).x, 400.0f);
        s.moveTo(1, outside);
        s.release(1, outside);
    }
    SECTION("back at its start") {
        s.moveTo(1, s.middleOf(1));
        s.release(1, s.middleOf(1));
    }
    CHECK(s.part() == before);
    CHECK(s.selected() == -1); // it is not a click
}

TEST_CASE("An empty step has nothing to move") { // F6
    Sequencer s({note(5)});
    const Part before = s.part();
    s.drag(2, 5);
    CHECK(s.part() == before);
}

TEST_CASE("A small movement inside a step is a click") { // F6
    Sequencer s({note(1)});
    s.press(1);
    const auto near = s.middleOf(1) + juce::Point<float>(5.0f, 5.0f);
    s.moveTo(1, near);
    s.release(1, near);
    CHECK(s.selected() == 1);
}

TEST_CASE("A drag ends if the version changes") { // F6
    Sequencer s({note(1), note(5, 72)});
    s.change([](Session& session) {
        auto& track = session.tracks[0];
        track.versions.push_back(track.versions[0]);
        track.versions.back().number = 2;
    });
    s.press(1);
    s.moveTo(1, s.middleOf(5));
    s.processor->editSession(
        [](SessionController& c) { c.selectVersion(c.session().tracks[0].id, 1); });
    s.waitUntilIdle();
    REQUIRE(s.session().tracks[0].current()->number == 2);
    const auto before = s.session();
    s.moveTo(1, s.middleOf(5));
    s.release(1, s.middleOf(5));
    CHECK(s.session() == before);
}

TEST_CASE("The release of the button does nothing if the pressed step is gone") { // F6
    Sequencer s({note(2), note(20)}, 32);
    s.allSteps().setSelectedId(48, juce::sendNotificationSync);
    s.update();
    s.clickPage(2);
    const bool moves = GENERATE(false, true);
    CAPTURE(moves);
    s.press(4); // step 37, a copy of step 5
    CHECK(s.press(kUndo));
    const Part before = s.part();
    REQUIRE(before.steps == 32);
    if (moves)
        s.moveTo(4, s.middleOf(6));
    s.release(4, s.middleOf(moves ? 6 : 4));
    CHECK(s.part() == before);
    CHECK(s.selected() == -1);
}

TEST_CASE("The release of the button acts only on the step that the user pressed") { // F6
    Sequencer s({note(3)}, 32);
    const Part before = s.part();
    SECTION("a key shows the next page") {
        s.press(15);
        s.key(juce::KeyPress::rightKey);
        REQUIRE(s.shownPage().startsWith("page 2"));
        s.release(15, s.middleOf(15));
        CHECK(s.selected() == 16);
        CHECK(s.part() == before);
    }
    SECTION("a key selects a step of the same page") {
        s.press(3);
        s.key(juce::KeyPress::rightKey);
        REQUIRE(s.selected() == 4);
        s.release(3, s.middleOf(3));
        CHECK(s.selected() == 3);
        CHECK(s.part() == before);
    }
}

TEST_CASE("The release of the button after an edit with a key is not a click") { // F6
    Sequencer s({note(3)});
    s.press(3);
    SECTION("Delete") {
        s.key(juce::KeyPress::deleteKey);
        CHECK(s.stepsWithNotes().empty());
    }
    SECTION("Command and an arrow key") {
        s.key(juce::KeyPress::rightKey, kCommand);
        CHECK(s.stepsWithNotes() == std::vector<int>{4});
    }
    SECTION("Return") {
        s.key(juce::KeyPress::returnKey); // selects the step
        CHECK(s.selected() == 3);
    }
    const Part edited = s.part();
    s.release(3, s.middleOf(3));
    CHECK(s.part() == edited);
}

// --- selection ---

TEST_CASE("A different track ends the selection, and the same track keeps it") { // F6
    Sequencer s({note(2)});
    const auto tracks = s.session().tracks;
    s.clickStep(2);
    s.actions().select(tracks[0].id);
    CHECK(s.selected() == 2);
    s.actions().select(tracks[1].id);
    CHECK(s.selected() == -1);
    s.actions().select(tracks[0].id);
    CHECK(s.selected() == -1);
}

TEST_CASE("A version without the selected step ends the selection") { // F6
    Sequencer s({note(2), note(20)}, 32);
    s.clickPage(1);
    s.clickStep(4);
    REQUIRE(s.selected() == 20);
    s.allSteps().setSelectedId(16, juce::sendNotificationSync);
    s.update();
    CHECK(s.selected() == -1);
    CHECK(s.shownPage() == "page 1 of 1, shown");
}

TEST_CASE("The steps on a pad do not select a step") { // F6, T8
    Sequencer s({note(0)});
    auto& steps = *findAll<StepStrip>(s.editor).front();
    const juce::Point<float> first(1.0f, 5.0f);
    steps.mouseUp(mouseAt(steps, first, first));
    s.update();
    CHECK(s.part().mutedSteps == std::vector<int>{0});
    CHECK(s.selected() == -1);
    CHECK(s.title().endsWith("step 1, page 1, 1 note, C4, off"));
}

// --- pages, Follow and the playhead ---

TEST_CASE("The sequencer follows the page that plays until the user selects a page or a step") { // F6
    Sequencer s({note(0)}, 48);
    s.playAt(17);
    CHECK(s.shownPage() == "page 2 of 3, shown, plays");
    SECTION("a page") {
        s.clickPage(0);
        CHECK(s.shownPage() == "page 1 of 3, shown");
        s.playAt(33);
        CHECK(s.shownPage() == "page 1 of 3, shown");
        click(s.editor, "Follow the playing page");
        CHECK(s.shownPage() == "page 3 of 3, shown, plays");
    }
    SECTION("a step") {
        s.clickStep(0);
        REQUIRE(s.selected() == 16);
        s.playAt(33);
        CHECK(s.shownPage() == "page 2 of 3, shown");
        s.key(juce::KeyPress::escapeKey);
        CHECK(s.shownPage() == "page 3 of 3, shown, plays");
    }
}

TEST_CASE("The page does not change while the user holds the mouse button") { // F6
    Sequencer s({note(3)}, 32);
    s.playAt(1);
    s.press(3);
    s.playAt(17);
    CHECK(s.shownPage() == "page 1 of 2, shown");
    s.release(3, s.middleOf(3));
    CHECK(s.selected() == 3);
}

TEST_CASE("The playheads of tracks with 12 and 16 steps run freely") { // F6, T6
    Sequencer s({note(0)}, 12);
    const auto pictureAt = [&](double step) {
        s.sequencer().showPlayback(step / 4.0);
        return pictureOf(s.strip());
    };
    const auto first = pictureAt(0);
    CHECK(pictureAt(12) == first);
    CHECK(pictureAt(13.9) == pictureAt(1));
    CHECK(pictureAt(240) == first);
    CHECK_FALSE(pictureAt(16) == first);
    CHECK_FALSE(pictureAt(-4) == first);
    s.change([](Session& session) { session.tracks[0].versions[0].part.steps = 16; });
    const auto second = pictureAt(0);
    CHECK(pictureAt(16) == second);
    CHECK_FALSE(pictureAt(12) == second);
}

// --- length ---

TEST_CASE("The length has the steps that play and the steps of all pages") { // F6, T6
    Sequencer s({note(0), note(14)}, 12, 3);
    CHECK(s.playedSteps().valueText() == "12");
    CHECK(s.allSteps().getText() == "16");
    REQUIRE(s.allSteps().getNumItems() == 3); // up to the global length
    CHECK(s.allSteps().getItemText(2) == "48");

    s.playedSteps().showValueEditor();
    auto& field = *findAll<juce::TextEditor>(s.playedSteps()).front();
    field.setText("7", juce::dontSendNotification);
    field.onReturnKey();
    s.update();
    CHECK(s.part().steps == 7);
    CHECK(s.playedSteps().valueText() == "7");
    CHECK(pressKey(s.playedSteps(), juce::KeyPress(juce::KeyPress::upKey)));
    s.update();
    CHECK(s.part().steps == 8);
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 14}); // the notes after the end stay
}

TEST_CASE("A longer track gets copies of its pages, and one undo takes them back") { // F6
    Sequencer s({note(3)});
    const Part before = s.part();
    s.allSteps().setSelectedId(48, juce::sendNotificationSync);
    s.update();
    CHECK(s.part().steps == 48);
    CHECK(s.part().bars == 3);
    CHECK(s.stepsWithNotes() == std::vector<int>{3, 19, 35});
    CHECK(s.playedSteps().valueText() == "48");
    CHECK(s.press(kUndo));
    CHECK(s.part() == before);
    CHECK(s.allSteps().getText() == "16");
}

TEST_CASE("A page that does not fit stays empty, and the notice tells it") { // F6
    std::vector<Note> notes;
    for (int i = 0; i < 150; ++i)
        notes.push_back(note(i / 10, 30 + i % 60));
    Sequencer s(notes);
    s.allSteps().setSelectedId(64, juce::sendNotificationSync);
    s.update();
    CHECK(s.part().bars == 4);
    CHECK(s.part().notes.size() == 300);
    CHECK(s.processor->notice() ==
          "Pages 3 and 4 stay empty, because the track would have too many notes.");
}

TEST_CASE("A drag of the length is one change") { // F6
    Sequencer s({note(0)});
    auto& control = s.playedSteps();
    const juce::Point<float> start(10.0f, 10.0f);
    const auto dragBy = [&](float pixels) {
        control.mouseDown(mouseAt(control, start, start));
        for (float y = 10.0f; y <= pixels; y += 10.0f)
            control.mouseDrag(mouseAt(control, start.translated(0.0f, y), start));
        control.mouseUp(mouseAt(control, start.translated(0.0f, pixels), start));
        s.update();
    };
    dragBy(40.0f);
    const int first = s.part().steps;
    REQUIRE(first < 14);
    dragBy(40.0f);
    REQUIRE(s.part().steps < first);
    s.press(kUndo);
    CHECK(s.part().steps == first);
    s.press(kUndo);
    CHECK(s.part().steps == 16);
}

TEST_CASE("One movement of the wheel over the length is one change") { // F6, U7
    Sequencer s({note(0)}, 64);
    s.clickStep(5);
    const Part before = s.part();
    FakeWindow window(s.editor);
    window.activate();
    s.playedSteps().grabKeyboardFocus();
    for (int i = 0; i < 6; ++i) {
        scroll(s.playedSteps(), -2.0f, 20);
        s.update();
    }
    REQUIRE(s.part().steps < 60);
    s.press(kUndo);
    CHECK(s.part() == before);
    waitForWheelPause();
    CHECK(s.playedSteps().valueText() == "64");
}

TEST_CASE("The length shows the length of the track after an undo in the middle of a drag") { // F6
    Sequencer s({note(0)});
    const bool isUpdated = GENERATE(true, false);
    CAPTURE(isUpdated);
    auto& control = s.playedSteps();
    const juce::Point<float> start(10.0f, 10.0f);
    control.mouseDown(mouseAt(control, start, start));
    control.mouseDrag(mouseAt(control, start.translated(0.0f, 40.0f), start));
    if (isUpdated)
        s.update();
    REQUIRE(s.part().steps < 16);
    CHECK(pressKey(s.strip(), kUndo));
    if (isUpdated)
        s.update();
    control.mouseUp(mouseAt(control, start.translated(0.0f, 40.0f), start));
    s.update();
    CHECK(s.part().steps == 16);
    CHECK(control.valueText() == "16");
}

TEST_CASE("An update of the sequencer does not take back a choice of the length") { // F6
    Sequencer s({note(3)});
    s.allSteps().setSelectedId(32); // as the menu does it: JUCE sends the choice later
    s.processor->editSession([](SessionController& c) { c.toggleStep(c.session().tracks[0].id, 3); });
    s.sequencer().setView(s.view()); // before the message of the list
    s.update();
    CHECK(s.part().steps == 32);
    CHECK(s.allSteps().getText() == "32");
}

TEST_CASE("The gestures of two editors are different changes") { // F6
    const auto first = TrackActions::newGesture();
    Host host;
    juce::Component owner;
    TrackActions actions(*host.processor, owner);
    CHECK(actions.newGesture() > first);
}

TEST_CASE("The sequencer shows the length that the global length permits") { // F6, T6
    Sequencer s({note(0), note(40)}, 64, 2);
    CHECK(s.playedSteps().valueText() == "32");
    CHECK(s.allSteps().getText() == "32");
    CHECK(s.allSteps().getNumItems() == 2);
    CHECK(pressKey(s.playedSteps(), juce::KeyPress(juce::KeyPress::downKey)));
    s.update();
    CHECK(s.part().steps == 31);
    CHECK(s.part().bars == 2);
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 40});
}

TEST_CASE("An old track has eight pages until the user changes its length") { // F6, T6
    Sequencer s({note(0), note(100)}, 128, kLegacyBars);
    CHECK(s.playedSteps().valueText() == "128");
    CHECK(s.allSteps().getText() == "128");
    s.clickPage(6);
    CHECK(s.shownPage() == "page 7 of 8, shown");
    s.allSteps().setSelectedId(32, juce::sendNotificationSync);
    s.update();
    CHECK(s.part().steps == 32);
    CHECK(s.allSteps().getNumItems() == 4);
    CHECK(s.shownPage() == "page 2 of 2, shown");
}

// --- Reset notes, undo and redo ---

TEST_CASE("Reset notes brings back the notes of the model") { // F6
    Sequencer s({note(3)}, 12);
    const Part before = s.part();
    auto& reset = *findButton(s.editor, "Reset notes");
    CHECK_FALSE(reset.isEnabled());
    s.clickStep(3);
    s.clickStep(3); // a mute is not a change of a note
    CHECK_FALSE(reset.isEnabled());
    s.clickStep(5);
    CHECK(reset.isEnabled());
    click(s.editor, "Reset notes");
    CHECK(s.part().notes == before.notes);
    CHECK(s.part().mutedSteps == std::vector<int>{3}); // the mutes stay
    CHECK_FALSE(reset.isEnabled());
    s.press(kUndo);
    CHECK(s.stepsWithNotes() == std::vector<int>{3, 5});
    CHECK(reset.isEnabled());
}

TEST_CASE("Undo selects the track that changed") { // F6
    Sequencer s({note(0)});
    const auto tracks = s.session().tracks;
    s.clickStep(4);
    s.actions().select(tracks[2].id);
    s.update();
    CHECK(s.press(kUndo));
    CHECK(s.actions().selected() == tracks[0].id);
    CHECK(s.stepsWithNotes() == std::vector<int>{0});
    s.actions().select(tracks[2].id);
    s.update();
    CHECK(s.press(kRedo));
    CHECK(s.actions().selected() == tracks[0].id);
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 4});
}

TEST_CASE("Undo also takes back the global length") { // F6
    Sequencer s({note(0)});
    s.processor->editSession([](SessionController& c) { c.setBars(2); });
    s.update();
    s.log.clear();
    CHECK(s.press(kUndo));
    CHECK(s.session().bars == 4);
    CHECK(s.log.projectChanges == 1);
    CHECK_FALSE(s.press(kUndo)); // without a change, the host gets the key
    CHECK(s.press(kRedo));
    CHECK(s.session().bars == 2);
    CHECK_FALSE(s.press(kRedo));
}

// --- hidden and empty ---

TEST_CASE("The sequencer can hide, also after the window opens again") { // F6
    Sequencer s({note(0)});
    s.editor.setSize(800, 512);
    auto& pads = *findAll<PadGrid>(s.editor).front();
    CHECK(s.sequencer().getHeight() == 76);
    CHECK(pads.getHeight() == 338);
    click(s.editor, "Hide sequencer");
    CHECK(s.sequencer().getHeight() == 20);
    CHECK(pads.getHeight() == 394);
    CHECK_FALSE(isVisibleIn(s.editor, s.strip()));

    s.closeEditor();
    auto& again = s.openEditor();
    CHECK(findButton(again, "Hide sequencer") == nullptr);
    click(again, "Show sequencer");
    CHECK(isVisibleIn(again, *findAll<SequencerStrip>(again).front()));
    CHECK(findButton(again, "Show sequencer") == nullptr);
}

TEST_CASE("An empty track shows a text, and the controls are disabled") { // F6
    Sequencer s({note(0)});
    s.actions().addTrack();
    s.update();
    const auto blocks = findAll<TextBlock>(s.sequencer());
    REQUIRE(blocks.size() == 1);
    CHECK(isVisibleIn(s.editor, *blocks.front()));
    CHECK(blocks.front()->text() ==
          "This track is empty. Generate a sound, paste a track, or load a preset or an example.");
    CHECK_FALSE(isVisibleIn(s.editor, s.strip()));
    juce::Component* const controls[] = {&s.pages(), &s.playedSteps(), &s.allSteps(),
                                         findButton(s.editor, "Follow the playing page"),
                                         findButton(s.editor, "Reset notes")};
    for (auto* control : controls)
        CHECK_FALSE(control->isEnabled());
    CHECK(findButton(s.editor, "Hide sequencer")->isEnabled());
}

// --- layout, focus and screen reader ---

TEST_CASE("The parts of the sequencer do not overlap at the three sizes") { // F6, U8
    const auto [size, height, stepWidth] =
        GENERATE(std::tuple(juce::Point<int>(800, 512), 76, 29),
                 std::tuple(juce::Point<int>(1180, 756), 112, 49),
                 std::tuple(juce::Point<int>(1600, 1024), 146, 72));
    Sequencer s({note(0)}, 128, kLegacyBars);
    s.editor.setSize(size.x, size.y);
    s.update();
    CHECK(s.sequencer().getHeight() == height);
    CHECK(s.strip().getWidth() / kStepsPerBar == stepWidth);
    juce::Component* const areas[] = {&s.header(), findAll<PadGrid>(s.editor).front(), &s.sequencer(),
                                      &s.sidePanel()};
    const auto checkApart = [](const juce::Component& parent, const std::vector<juce::Component*>& parts) {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            CAPTURE(i, parts[i]->getBounds().toString().toStdString());
            CHECK(parent.getLocalBounds().contains(parts[i]->getBounds()));
            for (std::size_t k = i + 1; k < parts.size(); ++k)
                CHECK_FALSE(parts[i]->getBounds().intersects(parts[k]->getBounds()));
        }
    };
    checkApart(s.editor, {std::begin(areas), std::end(areas)});
    std::vector<juce::Component*> parts;
    for (auto* part : s.sequencer().getChildren())
        if (part->isVisible())
            parts.push_back(part);
    CHECK(parts.size() == 8);
    checkApart(s.sequencer(), parts);
}

TEST_CASE("The Tab key goes from the pads to the sequencer and then to the side panel") { // F6, U6
    Sequencer s({note(0)});
    FakeWindow window(s.editor);
    window.activate();
    const auto isIn = [](juce::Component& area) { return area.hasKeyboardFocus(true); };
    auto& pads = *findAll<PadGrid>(s.editor).front();
    std::vector<int> order; // 1: pads, 2: sequencer, 3: side panel
    findAll<TrackPad>(s.editor).back()->grabKeyboardFocus();
    for (int i = 0; i < 100 && (order.empty() || order.back() != 3); ++i) {
        const int area = isIn(pads) ? 1 : isIn(s.sequencer()) ? 2 : isIn(s.sidePanel()) ? 3 : 0;
        if (order.empty() || order.back() != area)
            order.push_back(area);
        window.press(juce::KeyPress::tabKey);
    }
    CHECK(order == std::vector<int>{1, 2, 3});
}

TEST_CASE("The keyboard focus stays in the sequencer when its control goes away") { // F6, U6
    Sequencer s({note(0)});
    s.clickStep(4);
    FakeWindow window(s.editor);
    window.activate();
    findButton(s.editor, "Reset notes")->grabKeyboardFocus();
    window.press(juce::KeyPress::returnKey);
    REQUIRE_FALSE(findButton(s.editor, "Reset notes")->isEnabled());
    CHECK(s.strip().hasKeyboardFocus(false));
    findButton(s.editor, "Hide sequencer")->grabKeyboardFocus();
    window.press(juce::KeyPress::returnKey);
    REQUIRE(findButton(s.editor, "Show sequencer") != nullptr);
    CHECK(findButton(s.editor, "Show sequencer")->hasKeyboardFocus(false));
    window.press(juce::KeyPress::returnKey);
    CHECK(findButton(s.editor, "Hide sequencer")->hasKeyboardFocus(false));
}

TEST_CASE("A text field with the focus keeps its own undo") { // F6
    Sequencer s({note(0)});
    s.clickStep(4);
    s.key(juce::KeyPress::escapeKey); // the page "Step" has no prompt
    FakeWindow window(s.editor);
    window.activate();
    const auto fields = findAll<juce::TextEditor>(*findAll<PromptSection>(s.editor).front());
    auto& prompt = *fields.back();
    prompt.grabKeyboardFocus();
    REQUIRE(prompt.hasKeyboardFocus(true));
    const auto text = prompt.getText();
    prompt.insertTextAtCaret("new ");
    window.press('z', kCommand);
    CHECK(prompt.getText() == text);
    for (int i = 0; i < 3; ++i)
        window.press('z', kCommand); // the field has nothing more to take back
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 4});

    s.strip().grabKeyboardFocus();
    window.press('z', kCommand);
    CHECK(s.stepsWithNotes() == std::vector<int>{0});
    window.press('z', kCommand | juce::ModifierKeys::shiftModifier);
    CHECK(s.stepsWithNotes() == std::vector<int>{0, 4});
}

TEST_CASE("A screen reader gets the state of the step") { // F6, U6
    Sequencer s({note(4, 55), note(4, 51), note(12, 48)}, 12);
    s.change([](Session& session) {
        auto& part = session.tracks[0].versions[0].part;
        StepSettings settings = shiftOf(4, -0.25);
        settings.retrig = Retrig();
        settings.condition = StepCondition();
        settings.values[0] = part.knobs[0].min;
        part.stepSettings = {settings};
        part.mutedSteps = {12};
    });
    s.clickStep(4);
    CHECK(s.title() == "Steps of track 1, step 5, page 1, 2 notes, D#3 and G3, on, 1 knob value, "
                       "Texture, retrig 1/32, condition 50 percent, shift -25 percent, selected");
    s.key(juce::KeyPress::rightKey);
    s.key(juce::KeyPress::escapeKey);
    CHECK(s.title() == "Steps of track 1, step 6, page 1, no note");
    s.clickStep(12);
    s.key(juce::KeyPress::escapeKey);
    CHECK(s.title() == "Steps of track 1, step 13, page 1, 1 note, C3, off, after the end of the track");
    CHECK(s.pages().getTitle() == "Pages of track 1");
    CHECK(s.playedSteps().getTitle() == "Steps that play");
    CHECK(s.allSteps().getTitle() == "Steps of all pages");
}

TEST_CASE("The text of a condition and the name of a drum") { // F6, U6
    StepCondition condition;
    condition.inverted = true;
    CHECK(describeCondition(condition) == "condition not 50 percent");
    condition = {StepCondition::Kind::ratio, 50, 1, 4, false};
    CHECK(describeCondition(condition) == "condition 1 of 4");
    condition.inverted = true;
    CHECK(describeCondition(condition) == "condition not 1 of 4");
    condition = {StepCondition::Kind::first, 50, 1, 2, true};
    CHECK(describeCondition(condition) == "condition not first cycle");
    CHECK(noteText(60, true) == "C4");
    CHECK(noteText(36, false) == "Kick");
    CHECK(noteText(56, false) == "Drum 56");
}

TEST_CASE("The number of the notes and the diamond do not cover each other") { // F6, U8
    std::vector<Note> notes;
    for (int i = 0; i < 11; ++i)
        notes.push_back(note(4, 50 + i, 0.1));
    Sequencer s(notes);
    s.editor.setSize(800, 512); // the narrowest steps
    s.update();
    const auto picture = [&](bool hasValue) {
        s.change([&](Session& session) {
            session.tracks[0].versions[0].part.stepSettings.clear();
            if (hasValue)
                session.tracks[0].versions[0].part.stepSettings = {settingsWithValue(4)};
        });
        return s.strip().createComponentSnapshot(s.strip().getLocalBounds(), true, 1.0f);
    };
    const auto without = picture(false);
    const auto with = picture(true);
    const int left = 4 * s.strip().getWidth() / 16;
    const int right = 5 * s.strip().getWidth() / 16;
    int firstRow = with.getHeight(); // of the diamond
    for (int y = with.getHeight() - 1; y >= 0; --y)
        for (int x = left; x < right; ++x)
            if (with.getPixelAt(x, y) != without.getPixelAt(x, y))
                firstRow = y;
    REQUIRE(firstRow < with.getHeight());
    CHECK(firstRow >= 2 + 3 + 11 - 1); // the number has 11 pixels
}

TEST_CASE("Each form of a step has its own picture") { // F6, U6
    Sequencer s({note(0), note(2, 60, 0.4), note(3), note(3, 64)});
    const auto pictureWith = [&](const std::function<void(Part&)>& action) {
        s.change([&](Session& session) {
            Part& part = session.tracks[0].versions[0].part;
            part.mutedSteps.clear();
            part.stepSettings.clear();
            part.steps = 16;
            part.notes = {note(0), note(2, 60, 0.4), note(3), note(3, 64)};
            action(part);
        });
        return pictureOf(s.strip());
    };
    const auto with = [&](const std::function<void(StepSettings&)>& action) {
        return pictureWith([&](Part& part) {
            StepSettings settings;
            action(settings);
            part.stepSettings = {settings};
        });
    };
    const auto pictureOfSelected = [&](int step) {
        pictureWith([](Part&) {});
        s.actions().selectStep(step);
        s.update();
        const auto picture = pictureOf(s.strip());
        s.actions().selectStep(-1);
        s.update();
        return picture;
    };
    const auto pictureOfDrag = [&](int to) {
        pictureWith([](Part&) {});
        s.press(0);
        s.moveTo(0, to >= 0 ? s.middleOf(to) : juce::Point<float>(5.0f, 400.0f));
        const auto picture = pictureOf(s.strip());
        s.strip().cancelDrag();
        return picture;
    };
    const std::vector<juce::MemoryBlock> pictures{
        pictureWith([](Part&) {}),
        pictureWith([](Part& part) { part.mutedSteps = {0}; }),
        pictureWith([](Part& part) { part.steps = 12; }),
        with([](StepSettings& settings) { settings.shift = 0.25; }),
        with([](StepSettings& settings) { settings.shift = -0.25; }),
        with([](StepSettings& settings) { settings.retrig = Retrig(); }),
        with([](StepSettings& settings) { settings.condition = StepCondition(); }),
        with([](StepSettings& settings) { settings.values[kOldKnobCount - 1] = 0.5; }),
        pictureWith([](Part& part) { // the diamond of a muted step is an outline
            part.mutedSteps = {0};
            part.stepSettings = {settingsWithValue(0)};
        }),
        pictureWith([](Part& part) { part.notes.pop_back(); }), // without the number of the notes
        pictureOfSelected(3),
        pictureOfSelected(4),
        pictureOfDrag(9),
        pictureOfDrag(10),
        pictureOfDrag(-1),
    };
    for (std::size_t i = 0; i < pictures.size(); ++i)
        for (std::size_t k = i + 1; k < pictures.size(); ++k) {
            CAPTURE(i, k);
            CHECK_FALSE(pictures[i] == pictures[k]);
        }
}
