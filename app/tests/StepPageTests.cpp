// The page "Step" of the side panel (F6), without a window.
#include "FakeWindow.h"
#include "SequencerTestSupport.h"
#include "ui/Theme.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;
using Catch::Approx;

namespace {

StepSettings settingsAt(int step) {
    return shiftOf(step, 0.0);
}

struct Page : Sequencer {
    using Sequencer::Sequencer;
    explicit Page(std::vector<Note> notes, const std::vector<StepSettings>& settings)
        : Sequencer(std::move(notes)) {
        changePart([&](Part& part) { part.stepSettings = settings; });
    }
    template <typename Change> void changePart(Change&& action) {
        change([&](Session& session) { action(session.tracks[0].versions[0].part); });
    }

    StepPage& page() { return *findAll<StepPage>(editor).front(); }
    bool isShown() { return isVisibleIn(editor, page()); }
    void select(int step) {
        actions().selectStep(step);
        update();
        REQUIRE(isShown() == (step >= 0));
    }
    /// The visible part of the page with this accessible name.
    template <typename C> C& find(const juce::String& title) {
        CAPTURE(title);
        const auto all = findAll<C>(page());
        const auto found = std::find_if(all.begin(), all.end(), [&](C* part) {
            return part->getTitle() == title && isVisibleIn(editor, *part);
        });
        REQUIRE(found != all.end());
        return **found;
    }
    ValueControl& control(const juce::String& title) { return find<ValueControl>(title); }
    juce::ComboBox& box(const juce::String& title) { return find<juce::ComboBox>(title); }
    KnobControl& knob(std::size_t index) { return page().knob(index); }
    NoteKeyboard& keyboard() { return *findAll<NoteKeyboard>(page()).front(); }
    DrumList& drums() { return *findAll<DrumList>(page()).front(); }

    void clickOn(const juce::String& name) { click(page(), name); }
    /// Drags the control up in steps of 10 pixels, or down with a negative number.
    void drag(ValueControl& target, int tens) {
        startDrag(target, tens);
        endDrag(target);
    }
    void startDrag(ValueControl& target, int tens) {
        target.mouseDown(mouseAt(target, kStart, kStart));
        const float direction = tens < 0 ? 10.0f : -10.0f;
        for (int i = 1; i <= std::abs(tens); ++i) {
            const auto place = kStart.translated(0.0f, direction * static_cast<float>(i));
            target.mouseDrag(mouseAt(target, place, kStart));
        }
    }
    void endDrag(ValueControl& target) {
        target.mouseUp(mouseAt(target, kStart.translated(0.0f, 10.0f), kStart));
        update();
    }
    void press(ValueControl& target, int keyCode) {
        CHECK(pressKey(target, juce::KeyPress(keyCode)));
        update();
    }
    void type(ValueControl& target, const juce::String& text) {
        target.showValueEditor();
        auto& field = *findAll<juce::TextEditor>(target).front();
        field.setText(text, juce::dontSendNotification);
        field.onReturnKey();
        update();
    }
    void choose(juce::ComboBox& list, const juce::String& text) {
        for (int i = 0; i < list.getNumItems(); ++i)
            if (list.getItemText(i) == text)
                list.setSelectedItemIndex(i, juce::sendNotificationSync);
        update();
    }
    /// Return on this pitch, as a click.
    void toggle(NotePicker& picker, int pitch) {
        picker.showPitch(pitch);
        CHECK(pressKey(picker, juce::KeyPress(juce::KeyPress::returnKey)));
        update();
    }
    void undo() {
        CHECK(pressKey(page(), kUndo));
        update();
    }
    static juce::String describe(juce::Component& part) {
        return part.createAccessibilityHandler()->getTitle();
    }

    std::vector<int> pitches() const {
        std::vector<int> all;
        for (const Note& n : part().notes)
            all.push_back(n.pitch);
        return all;
    }
    /// The settings of the step, also without an entry.
    StepSettings settings(int step) const {
        const Part current = part();
        const auto* found = findSettings(current.stepSettings, step);
        return found != nullptr ? *found : settingsAt(step);
    }

private:
    static constexpr juce::Point<float> kStart{5.0f, 5.0f};
};

} // namespace

// --- the page ---

TEST_CASE("A selected step shows its page, and the button Track goes back") { // F6, U4
    Page s({note(4)});
    CHECK_FALSE(s.isShown());
    REQUIRE(findButton(s.sidePanel(), "Copy track") != nullptr);
    s.clickStep(4);
    CHECK(s.isShown());
    CHECK(s.page().getTitle() == "Step 5 of track 1");
    CHECK(findButton(s.sidePanel(), "Copy track") == nullptr);
    s.clickOn("Track");
    CHECK_FALSE(s.isShown());
    CHECK(s.selected() == -1);
    CHECK(findButton(s.sidePanel(), "Copy track") != nullptr);
}

TEST_CASE("A different track shows the page Track") { // F6
    Page s({note(4)});
    s.select(4);
    s.actions().select(s.session().tracks[1].id);
    s.update();
    CHECK_FALSE(s.isShown());
}

TEST_CASE("Step on switches the step, and Remove notes keeps its settings") { // F6, T8
    Page s({note(4, 60), note(4, 63), note(6)}, {shiftOf(4, 0.25)});
    s.select(4);
    auto& box = s.find<juce::ToggleButton>("Step on, step 5");
    CHECK(box.getToggleState());
    s.log.clear();
    s.clickOn("Step on");
    CHECK(s.part().mutedSteps == std::vector<int>{4});
    CHECK_FALSE(box.getToggleState());
    CHECK(s.log.projectChanges == 1); // H6
    s.clickOn("Step on");
    CHECK(s.part().mutedSteps.empty());

    s.clickOn("Remove notes");
    CHECK(s.stepsWithNotes() == std::vector<int>{6});
    CHECK(s.settings(4) == shiftOf(4, 0.25));
    CHECK_FALSE(findButton(s.page(), "Remove notes")->isEnabled());
    s.undo();
    CHECK(s.stepsWithNotes() == std::vector<int>{4, 4, 6});
}

TEST_CASE("A step after the end tells that it does not play") { // F6
    Page s({note(0), note(13)}, 12);
    const juce::String text = "This step is after the end of the track. It does not play.";
    const auto showsText = [&] {
        const auto blocks = findAll<TextBlock>(s.page());
        return std::any_of(blocks.begin(), blocks.end(), [&](auto* block) {
            return isVisibleIn(s.editor, *block) && block->text() == text;
        });
    };
    s.select(13);
    CHECK(showsText());
    CHECK(findButton(s.page(), "Step on") == nullptr);
    CHECK(findButton(s.page(), "Remove notes") == nullptr);
    s.select(0);
    CHECK_FALSE(showsText());
    CHECK(findButton(s.page(), "Step on") != nullptr);
}

// --- keyboard and drums ---

TEST_CASE("A key adds a note to the step, or removes all notes with its pitch") { // F6
    Page s({note(4, 60), {1.1, 0.1, 60, 0.5}, note(4, 63), note(5, 60)});
    s.select(4);
    s.toggle(s.keyboard(), 60);
    CHECK(s.pitches() == std::vector<int>{63, 60}); // the other step keeps its note
    s.toggle(s.keyboard(), 67);
    CHECK(s.part().notes[1] == Note{1.0, 0.25, 67, 0.8});
    s.clickStep(8); // a new note gets the pitch that the user set last
    CHECK(s.part().notes.back().pitch == 67);
}

TEST_CASE("The keyboard has the pitches that sound") { // F6, T5
    Page s({note(4, 48), note(6, 51)});
    s.change([](Session& session) { session.scale.root = 2; }); // 48 sounds as 50
    s.select(4);
    CHECK(s.describe(s.keyboard()) == "Notes of step 5, D3, root of the scale, on");
    s.toggle(s.keyboard(), 57);
    CHECK(s.part().scale == s.session().scale);
    CHECK(s.pitches() == std::vector<int>{50, 57, 53}); // the others sound as before
    s.toggle(s.keyboard(), 50);
    CHECK(s.pitches() == std::vector<int>{57, 53});
}

TEST_CASE("A click on the keyboard finds the black and the white keys") { // F6
    Page s({note(0, 48)});
    s.select(4); // an empty step shows the octave of the note before
    auto& keys = s.keyboard();
    const float white = static_cast<float>(keys.getWidth()) / 14.0f;
    const auto clickAt = [&](float x, float y) {
        const juce::Point<float> place(x, y);
        keys.mouseDown(mouseAt(keys, place, place));
        keys.mouseUp(mouseAt(keys, place, place));
        s.update();
        return s.part().notes.back().pitch;
    };
    CHECK(clickAt(white * 0.5f, 40.0f) == 48);
    CHECK(clickAt(white * 1.0f, 5.0f) == 49);
    CHECK(clickAt(white * 1.5f, 40.0f) == 50);
    CHECK(clickAt(white * 3.0f, 5.0f) == 53); // no black key between E and F
    CHECK(clickAt(white * 13.5f, 40.0f) == 71);
    s.clickOn("One octave higher");
    CHECK(clickAt(white * 13.5f, 40.0f) == 83);
}

TEST_CASE("The arrow keys move the cursor of the keyboard") { // F6, U6
    Page s({note(4, 60)});
    s.select(4);
    const auto after = [&](int keyCode) {
        CHECK(pressKey(s.keyboard(), juce::KeyPress(keyCode)));
        return s.describe(s.keyboard()).fromFirstOccurrenceOf("step 5, ", false, false);
    };
    CHECK(after(juce::KeyPress::rightKey) == "C#4, not in the scale, off");
    CHECK(after(juce::KeyPress::rightKey) == "D4, in the scale, off");
    CHECK(after(juce::KeyPress::upKey) == "D5, in the scale, off");
    CHECK(after(juce::KeyPress::upKey) == "D6, in the scale, off");
    CHECK(after(juce::KeyPress::leftKey) == "C#6, not in the scale, off");
    for (int i = 0; i < 12; ++i)
        after(juce::KeyPress::downKey);
    CHECK(after(juce::KeyPress::downKey) == "C#-1, not in the scale, off");
    CHECK(after(juce::KeyPress::leftKey) == "C-1, root of the scale, off");
    CHECK(after(juce::KeyPress::leftKey) == "C-1, root of the scale, off");
    for (int i = 0; i < 12; ++i)
        after(juce::KeyPress::upKey);
    for (int i = 0; i < 12; ++i)
        after(juce::KeyPress::rightKey);
    CHECK(after(juce::KeyPress::rightKey) == "G9, in the scale, off"); // 127
    CHECK_FALSE(pressKey(s.keyboard(), juce::KeyPress(juce::KeyPress::spaceKey))); // for the transport
}

TEST_CASE("The octave buttons stop at both ends") { // F6
    Page s({note(4, 60)});
    s.select(4);
    for (int i = 0; i < 12; ++i)
        s.keyboard().moveOctaves(1);
    CHECK(s.describe(s.keyboard()).contains("G9")); // the cursor was in the higher octave
    CHECK(pictureOf(s.keyboard()).getSize() > 0); // the keys above 127 do not exist
    for (int i = 0; i < 12; ++i)
        s.keyboard().moveOctaves(-1);
    CHECK(s.describe(s.keyboard()).contains("G-1"));
}

TEST_CASE("A part without pitches has a list of drums") { // F6
    Page s({note(4, 36), note(6, 56), note(9, 41)});
    s.changePart([](Part& part) { part.pitched = false; });
    s.select(4);
    CHECK_FALSE(isVisibleIn(s.editor, s.keyboard()));
    REQUIRE(isVisibleIn(s.editor, s.drums()));
    CHECK(s.describe(s.drums()) == "Notes of step 5, Kick, on");
    const auto press = [&](int keyCode) { CHECK(pressKey(s.drums(), juce::KeyPress(keyCode))); };
    press(juce::KeyPress::rightKey);
    press(juce::KeyPress::rightKey);
    press(juce::KeyPress::downKey);
    CHECK(s.describe(s.drums()) == "Notes of step 5, Tom mid, off");
    press(juce::KeyPress::returnKey);
    s.update();
    CHECK(s.pitches() == std::vector<int>{36, 47, 56, 41});
    press(juce::KeyPress::leftKey);
    press(juce::KeyPress::downKey);
    CHECK(s.describe(s.drums()) == "Notes of step 5, Drum 56, off"); // the other numbers of the part
    press(juce::KeyPress::rightKey); // there is no other one
    CHECK(s.describe(s.drums()) == "Notes of step 5, Drum 56, off");
}

TEST_CASE("The list of drums has 18 drums at most") { // F6
    std::vector<Note> notes;
    for (int pitch = 70; pitch < 90; ++pitch)
        notes.push_back(note(8, pitch));
    Page s(notes);
    s.changePart([](Part& part) { part.pitched = false; });
    s.select(4);
    s.drums().showPitch(76); // 71 to 76 are after the twelve usual drums
    CHECK(s.describe(s.drums()).contains("Drum 76"));
    s.drums().showPitch(77);
    CHECK(s.describe(s.drums()).contains("Kick"));
}

TEST_CASE("Note 401 from the keyboard gives the notice") { // F6
    std::vector<Note> notes;
    for (int i = 0; i < 400; ++i)
        notes.push_back(note(i * 14 / 400, 30 + i % 60));
    Page s(notes);
    s.select(15);
    const Part before = s.part();
    s.toggle(s.keyboard(), 60);
    CHECK(s.part() == before);
    CHECK(s.processor->notice() ==
          "A track can have 400 notes at most. Remove a note, then add the new one.");
}

// --- the list of notes ---

TEST_CASE("The list changes the velocity and the length of one note") { // F6
    Page s({note(4, 51), note(4, 55)});
    s.select(4);
    s.type(s.control("Velocity of G3"), "35 %");
    s.type(s.control("Length of G3"), "1.3");
    CHECK(s.part().notes[0] == note(4, 51));
    CHECK(s.part().notes[1].velocity == Approx(0.35));
    CHECK(s.part().notes[1].duration == Approx(0.325));
    CHECK(s.control("Length of G3").valueText() == "1.3 steps");
    s.press(s.control("Length of G3"), juce::KeyPress::upKey); // to the next quarter of a step
    CHECK(s.part().notes[1].duration == Approx(0.375));
    s.type(s.control("Velocity of G3"), "0");
    CHECK(s.part().notes[1].velocity == Approx(0.05));
    s.type(s.control("Length of G3"), "999");
    CHECK(s.part().notes[1].duration == Approx(kMaxNoteBeats));
}

TEST_CASE("A drag of a velocity is one change") { // F6
    Page s({note(4, 51), note(4, 55)});
    s.select(4);
    const Part before = s.part();
    s.drag(s.control("Velocity of D#3"), -4);
    const double first = s.part().notes[0].velocity;
    CHECK(first == Approx(0.8 - 0.95 * 40 / 140).margin(0.011));
    s.drag(s.control("Velocity of D#3"), -2);
    CHECK(s.part().notes[0].velocity < first);
    CHECK(s.part().notes[1] == before.notes[1]);
    s.undo();
    CHECK(s.part().notes[0].velocity == first);
    s.undo();
    CHECK(s.part() == before);
    CHECK(s.control("Velocity of D#3").valueText() == "80 %");
}

TEST_CASE("The list keeps a drag while the interface updates") { // F6
    Page s({note(4, 60), note(4, 60, 0.5)}); // two equal pitches
    s.select(4);
    auto& second = *[&] {
        std::vector<ValueControl*> found;
        for (auto* control : findAll<ValueControl>(s.page()))
            if (control->getTitle() == "Velocity of C4")
                found.push_back(control);
        REQUIRE(found.size() == 2);
        return found[1];
    }();
    s.startDrag(second, 3);
    s.update();
    s.endDrag(second);
    CHECK(s.part().notes[0].velocity == 0.8);
    CHECK(s.part().notes[1].velocity > 0.65);
    CHECK(second.valueText() == juce::String(juce::roundToInt(s.part().notes[1].velocity * 100.0)) + " %");
}

TEST_CASE("Remove takes one note out of the step") { // F6
    Page s({note(4, 51), note(4, 55), note(4, 60)});
    s.select(4);
    s.clickOn("Remove G3");
    CHECK(s.pitches() == std::vector<int>{51, 60});
    CHECK(findButton(s.page(), "Remove G3") == nullptr);
    CHECK(findButton(s.page(), "Remove C4") != nullptr);
}

// --- knobs ---

TEST_CASE("A large knob changes only the step") { // F6, K4, K5, H6
    Page s({note(4)});
    s.select(4);
    const Part before = s.part();
    auto& knob = s.knob(1);
    const auto label = juce::String(before.knobs[1].label);
    CHECK(knob.getTitle() == label + " of step 5, Texture");
    CHECK(knob.position() == Approx(before.knobs[1].toNormalised(before.knobs[1].value)));
    const auto parameter = [&] { return s.parameter(0, SessionController::Param::knob2).getValue(); };
    const float normal = parameter();
    s.log.clear();
    s.drag(knob, 3);
    CHECK(s.log.gestures.empty());
    CHECK(s.log.values.empty());
    CHECK(s.log.projectChanges > 0);
    CHECK(parameter() == normal);
    CHECK(s.part().knobs == before.knobs); // no lock, and the same value
    const auto value = s.settings(4).values[1];
    REQUIRE(value);
    CHECK(before.knobs[1].toNormalised(*value) == Approx(knob.position()));
    CHECK_FALSE(s.settings(4).values[0]);
    const auto& padKnob = *findAll<KnobControl>(padOf(s.editor, s.session().tracks[0].id))[1];
    CHECK(padKnob.position() == Approx(before.knobs[1].toNormalised(before.knobs[1].value)));

    CHECK_FALSE(pressKey(knob, juce::KeyPress('l'))); // there is no lock here
    CHECK(findButton(knob, "Lock") == nullptr);
    s.undo(); // the drag was one change
    CHECK(s.part() == before);
}

TEST_CASE("A step value stays in the range of its knob") { // F6
    Page s({note(4)});
    s.select(4);
    const Knob knob = s.part().knobs[0];
    s.drag(s.knob(0), 40);
    CHECK(*s.settings(4).values[0] == Approx(knob.max));
    s.drag(s.knob(0), -40);
    CHECK(*s.settings(4).values[0] == Approx(knob.min));
    s.type(s.knob(0), "99999999");
    CHECK(*s.settings(4).values[0] == Approx(knob.max));
}

TEST_CASE("Reset gives the knob the value of the track again") { // F6
    StepSettings settings = settingsAt(4);
    Page s({note(4)});
    const Part plain = s.part();
    settings.values[0] = plain.knobs[0].min;
    settings.values[2] = plain.knobs[2].max;
    s.changePart([&](Part& part) { part.stepSettings = {settings}; });
    s.select(4);
    const auto button = [&](std::size_t i) { return findAll<juce::TextButton>(s.knob(i)).front(); };
    const auto normal = [&](std::size_t i) { return plain.knobs[i].toNormalised(plain.knobs[i].value); };
    CHECK(button(0)->getButtonText() == "Reset");
    CHECK(s.knob(0).position() == 0.0);
    CHECK(button(1)->getButtonText() == "Track value");
    CHECK_FALSE(button(1)->isEnabled());
    const int way = GENERATE(0, 1, 2, 3);
    CAPTURE(way);
    if (way == 0)
        click(s.knob(0), "Reset");
    if (way == 1)
        s.knob(0).mouseDoubleClick(mouseAt(s.knob(0), {5.0f, 5.0f}, {5.0f, 5.0f}));
    if (way == 2)
        s.press(s.knob(0), juce::KeyPress::deleteKey);
    if (way == 3) {
        s.clickOn("Reset all");
        CHECK_FALSE(findButton(s.page(), "Reset all")->isEnabled());
        CHECK(s.part().stepSettings.empty());
    }
    s.update();
    CHECK_FALSE(s.settings(4).values[0]);
    CHECK(s.settings(4).values[2].has_value() == (way != 3));
    CHECK(s.knob(0).position() == Approx(normal(0)));
    CHECK(button(0)->getButtonText() == "Track value");
    s.undo();
    CHECK(s.settings(4) == settings);
}

TEST_CASE("A knob without a step value follows the knob of the track") { // F6
    Page s({note(4)});
    s.select(4);
    s.parameter(0, SessionController::Param::knob1).setValue(0.9f); // automation of the host
    s.update();
    CHECK(s.knob(0).position() == Approx(0.9).margin(1e-4));
    CHECK(s.part().stepSettings.empty());
}

TEST_CASE("The knobs of the track tell how many steps have their own value") { // F6
    std::vector<StepSettings> list;
    for (const int step : {1, 4, 9}) {
        list.push_back(settingsAt(step));
        list.back().values[0] = 1.0;
    }
    list[0].values[3] = 0.1;
    Page s({note(4)});
    auto& pad = padOf(s.editor, s.session().tracks[0].id);
    juce::Component* const areas[] = {&pad, &s.sidePanel()};
    for (auto* area : areas) {
        const auto knobs = findAll<KnobControl>(*area);
        s.changePart([](Part& part) { part.stepSettings.clear(); });
        CHECK_FALSE(knobs[0]->getTooltip().contains("their own value"));
        const auto plain = pictureOf(*knobs[0]);
        s.changePart([&](Part& part) { part.stepSettings = list; });
        CHECK(knobs[0]->getTooltip().endsWith("3 steps have their own value."));
        CHECK(knobs[3]->getTooltip().endsWith("1 step has its own value."));
        CHECK_FALSE(knobs[1]->getTooltip().contains("own value"));
        CHECK_FALSE(pictureOf(*knobs[0]) == plain); // the diamond (U6)
    }
}

// --- shift, retrig, fade and condition ---

TEST_CASE("Shift moves the step by half a step at most") { // F6
    Page s({note(4)});
    s.select(4);
    s.type(s.control("Shift of step 5"), "-25");
    CHECK(s.settings(4).shift == -0.25);
    CHECK(s.control("Shift of step 5").valueText() == "-25 %");
    s.press(s.control("Shift of step 5"), juce::KeyPress::upKey);
    CHECK(s.settings(4).shift == -0.24);
    s.type(s.control("Shift of step 5"), "80");
    CHECK(s.settings(4).shift == 0.5);
    s.press(s.control("Shift of step 5"), juce::KeyPress::deleteKey);
    CHECK(s.part().stepSettings.empty());
}

TEST_CASE("A new retrig lasts one step, and Off removes it") { // F6
    Page s({note(4)});
    s.select(4);
    auto& rate = s.box("Retrig of step 5");
    REQUIRE(rate.getNumItems() == 9);
    CHECK_FALSE(s.control("Fade of the retrig of step 5").isEnabled());
    CHECK_FALSE(s.control("Length of the retrig of step 5").isEnabled());
    s.choose(rate, "1/16T");
    CHECK(s.settings(4).retrig == Retrig{RetrigRate::r16t, 1, 0.0});
    s.type(s.control("Length of the retrig of step 5"), "3");
    s.type(s.control("Fade of the retrig of step 5"), "-50");
    s.choose(rate, "1/32");
    CHECK(s.settings(4).retrig == Retrig{RetrigRate::r32, 3, -0.5});
    s.choose(rate, "Off");
    CHECK(s.part().stepSettings.empty());
    CHECK_FALSE(s.control("Fade of the retrig of step 5").isEnabled());
    s.undo();
    CHECK(s.settings(4).retrig == Retrig{RetrigRate::r32, 3, -0.5});
    CHECK(rate.getText() == "1/32");
}

TEST_CASE("A retrig with too many notes does not stay, and the notice tells it") { // F6
    std::vector<Note> notes;
    for (int i = 0; i < 40; ++i)
        notes.push_back(note(4, 40 + i));
    StepSettings settings = settingsAt(4);
    settings.retrig = Retrig{RetrigRate::r8, 64, 0.0}; // 32 hits for each note
    Page s(notes, {settings});
    s.select(4);
    const Part before = s.part();
    auto& rate = s.box("Retrig of step 5");
    s.choose(rate, "1/64T");
    CHECK(s.part() == before);
    CHECK(rate.getText() == "1/8");
    CHECK(s.processor->notice() ==
          "This retrig gives too many notes. Use a slower rate or a shorter length.");

    s.choose(rate, "1/16"); // 64 hits, 2560 events
    auto& length = s.control("Length of the retrig of step 5");
    s.type(length, "10");
    s.choose(rate, "1/64T"); // 60 hits
    REQUIRE(s.settings(4).retrig == Retrig{RetrigRate::r64t, 10, 0.0});
    s.type(length, "64");
    CHECK(s.settings(4).retrig->length == 10);
    CHECK(length.valueText() == "10 steps"); // the field shows the step again
}

TEST_CASE("A message that moves the panel does not move the value of a drag") { // F6, U7
    Page s({note(4)});
    s.select(4);
    auto& shift = s.control("Shift of step 5");
    s.startDrag(shift, 2);
    const double before = s.settings(4).shift;
    const auto window = [&] { return s.editor.getLocalPoint(&shift, juce::Point<float>(5.0f, 5.0f)); };
    const auto mouse = window().translated(0.0f, -20.0f);
    s.processor->setNotice("A message.");
    s.update();
    const auto place = shift.getLocalPoint(&s.editor, mouse);
    REQUIRE(place.y < -20.0f);
    shift.mouseDrag(mouseAt(shift, place, {5.0f, 5.0f}));
    CHECK(s.settings(4).shift == before);
    s.endDrag(shift);
}

TEST_CASE("The condition has a kind, its numbers and the opposite") { // F6
    using Kind = StepCondition::Kind;
    Page s({note(4)});
    s.select(4);
    auto& kind = s.box("Condition of step 5");
    REQUIRE(kind.getNumItems() == 4);
    auto& isInverted = s.find<juce::ToggleButton>("Not, condition of step 5");
    CHECK_FALSE(isInverted.isEnabled());
    s.choose(kind, "Probability");
    CHECK(s.settings(4).condition == StepCondition());
    s.type(s.control("Probability of step 5"), "120");
    CHECK(s.settings(4).condition->percent == 99);
    s.clickOn("Not, condition of step 5");
    CHECK(s.settings(4).condition == StepCondition{Kind::probability, 99, 1, 2, true});

    s.choose(kind, "A:B");
    CHECK(s.settings(4).condition == StepCondition{Kind::ratio, 50, 1, 2, true});
    s.type(s.control("B of the condition of step 5"), "7");
    s.type(s.control("A of the condition of step 5"), "9"); // B is the maximum
    CHECK(s.settings(4).condition == StepCondition{Kind::ratio, 50, 7, 7, true});
    s.type(s.control("B of the condition of step 5"), "3");
    CHECK(s.settings(4).condition == StepCondition{Kind::ratio, 50, 3, 3, true});
    CHECK(s.control("A of the condition of step 5").valueText() == "3");

    s.choose(kind, "1ST");
    s.clickOn("Not, condition of step 5");
    CHECK(s.settings(4).condition == StepCondition{Kind::first, 50, 1, 2, false});
    s.choose(kind, "Off");
    CHECK(s.part().stepSettings.empty());
    s.undo();
    CHECK(kind.getText() == "1ST");
}

// --- a different step ---

TEST_CASE("A drag and a value field end when the page shows a different step") { // F6
    Page s({note(4), note(5)});
    s.select(4);
    const bool isField = GENERATE(false, true);
    for (auto* control : {&s.control("Shift of step 5"), static_cast<ValueControl*>(&s.knob(0)),
                          &s.control("Velocity of C4")}) {
        s.actions().selectStep(4);
        s.update();
        if (isField) {
            control->showValueEditor();
            findAll<juce::TextEditor>(*control).front()->setText("7", juce::dontSendNotification);
        } else {
            s.startDrag(*control, 1);
        }
        const Part before = s.part();
        s.actions().selectStep(5);
        s.update();
        CHECK(findAll<juce::TextEditor>(*control).empty());
        control->mouseDrag(mouseAt(*control, {5.0f, 90.0f}, {5.0f, 5.0f}));
        s.endDrag(*control);
        CHECK(s.part() == before);
    }
}

TEST_CASE("The page keeps the drag of a note while a different edit removes it") { // F6
    Page s({note(4, 60), note(4, 64)});
    s.select(4);
    auto& velocity = s.control("Velocity of E4");
    s.startDrag(velocity, -1);
    s.clickOn("Remove notes");
    CHECK(s.part().notes.empty());
    CHECK_FALSE(findAll<NoteList>(s.page()).front()->getHeight() > 0);
}

TEST_CASE("The page ends a value field and the selection when a different session opens") { // F6, H6
    Page s({note(4), note(5)});
    s.select(4);
    auto& shift = s.control("Shift of step 5");
    shift.showValueEditor();
    auto& field = *findAll<juce::TextEditor>(shift).front();
    field.setText("30", juce::dontSendNotification);
    s.changePart([](Part& part) { part.title = "Other"; }); // with the same id and the same version
    CHECK(findAll<juce::TextEditor>(shift).empty());
    CHECK(s.part().stepSettings.empty());
    CHECK(s.selected() == -1);
    CHECK_FALSE(s.isShown());
}

TEST_CASE("An edit that comes before the update of the page does not change a different session") { // F6
    Page s({note(4)});
    s.select(4);
    auto& shift = s.control("Shift of step 5");
    auto other = s.session();
    other.tracks[0].versions[0].part.title = "Other";
    s.setState(saveSession(other));
    const auto expected = s.session();
    CHECK(pressKey(shift, juce::KeyPress(juce::KeyPress::upKey))); // no timer ran after the new state
    CHECK(s.session() == expected);
}

// --- the wheel, the keys and undo ---

TEST_CASE("One movement of the wheel is one change for undo") { // F6, U7
    Page s({note(4)});
    s.actions().remove(s.session().tracks[3].id);
    s.clickStep(8);
    s.select(4);
    const auto before = s.session();
    FakeWindow window(s.editor);
    window.activate();
    const auto canRestoreTrack = [&] {
        bool can = false;
        s.processor->gate().edit([&](const SessionController& c) { can = c.canUndoRemove(); });
        return can;
    };
    REQUIRE(canRestoreTrack());
    for (auto* control : {static_cast<ValueControl*>(&s.knob(0)), &s.control("Shift of step 5"),
                          &s.control("Velocity of C4"), &s.control("Length of C4")}) {
        CAPTURE(control->getTitle().toStdString());
        control->grabKeyboardFocus();
        for (int i = 0; i < 6; ++i) {
            scroll(*control, -4.0f, 20);
            s.update();
        }
        REQUIRE_FALSE(s.session() == before);
        CHECK(canRestoreTrack()); // the history has a place for 100 changes
        s.undo();
        CHECK(s.session() == before);
    }
}

TEST_CASE("The wheel starts a new change after a pause, a key and a different control") { // F6, U7
    Page s({note(4)});
    s.select(4);
    FakeWindow window(s.editor);
    window.activate();
    auto& knob = s.knob(0);
    knob.grabKeyboardFocus();
    scroll(knob, -20.0f, 5);
    s.update();
    const auto first = s.part();
    REQUIRE_FALSE(first.stepSettings.empty());
    const int way = GENERATE(0, 1, 2);
    CAPTURE(way);
    if (way == 0)
        waitForWheelPause();
    if (way == 1)
        window.press(juce::KeyPress::upKey);
    if (way == 2) {
        s.knob(1).grabKeyboardFocus();
        scroll(s.knob(1), -20.0f, 5);
        knob.grabKeyboardFocus();
    }
    const auto second = s.part();
    scroll(knob, -20.0f, 5);
    s.update();
    REQUIRE_FALSE(s.part() == second);
    s.undo();
    CHECK(s.part() == second);
    if (way != 0)
        s.undo();
    CHECK(s.part() == first);
    s.undo();
    CHECK(s.part().stepSettings.empty());
}

TEST_CASE("Small events of the wheel add up to a full step") { // F6, U7
    StepSettings settings = settingsAt(4);
    settings.retrig = Retrig();
    settings.condition = StepCondition{StepCondition::Kind::ratio, 50, 1, 4, false};
    Page s({note(4)}, {settings});
    s.select(4);
    FakeWindow window(s.editor);
    window.activate();
    for (const char* title : {"Velocity of C4", "Length of C4", "Shift of step 5",
                              "Fade of the retrig of step 5", "Length of the retrig of step 5",
                              "A of the condition of step 5", "B of the condition of step 5"}) {
        CAPTURE(title);
        auto& control = s.control(title);
        control.grabKeyboardFocus();
        const auto text = control.valueText();
        for (int i = 0; i < 20; ++i) {
            scroll(control, 2.0f);
            if (i % 5 == 0)
                s.update(); // the view does not take back a part of a step
        }
        CHECK_FALSE(control.valueText() == text);
    }
    waitForWheelPause();
    CHECK(s.settings(4).condition->b == 6); // 40 pixels are two steps
    CHECK(s.settings(4).condition->a == 3);
    CHECK(s.control("B of the condition of step 5").valueText() == "6");
}

TEST_CASE("An arrow key with Shift moves a control with full steps by one step") { // F6, U7
    StepSettings settings = settingsAt(4);
    settings.retrig = Retrig();
    settings.condition = StepCondition{StepCondition::Kind::ratio, 50, 1, 4, false};
    Page s({note(4)}, {settings});
    s.select(4);
    const auto pressUp = [&](const char* title) {
        auto& control = s.control(title);
        CHECK(pressKey(control, juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
        s.update();
        return control.valueText();
    };
    CHECK(pressUp("Velocity of C4") == "81 %");
    CHECK(pressUp("Length of C4") == "1.25 steps");
    CHECK(pressUp("Shift of step 5") == "1 %");
    CHECK(pressUp("Fade of the retrig of step 5") == "1 %");
    CHECK(pressUp("Length of the retrig of step 5") == "2 steps");
    CHECK(pressUp("B of the condition of step 5") == "5");
    CHECK(s.part().notes[0].velocity == Approx(0.81));
}

TEST_CASE("After an undo in the middle of a drag, the control shows the value of the step") { // F6
    Page s({note(4)});
    s.select(4);
    const Part before = s.part();
    const bool isUpdated = GENERATE(true, false); // is there an update of the page between the two?
    CAPTURE(isUpdated);
    for (const char* title : {"Velocity of C4", "Length of C4", "Shift of step 5", "knob"}) {
        CAPTURE(title);
        const bool isKnob = juce::String(title) == "knob";
        auto& control = isKnob ? static_cast<ValueControl&>(s.knob(0)) : s.control(title);
        const auto text = control.valueText();
        s.startDrag(control, -4);
        if (isUpdated)
            s.update();
        REQUIRE_FALSE(s.part() == before);
        CHECK(pressKey(s.page(), kUndo));
        if (isUpdated)
            s.update();
        s.endDrag(control);
        CHECK(s.part() == before);
        CHECK(control.valueText() == text);
        s.press(control, juce::KeyPress::downKey); // the control still works
        CHECK_FALSE(s.part() == before);
        s.undo();
        REQUIRE(s.part() == before);
    }
    s.clickOn("Remove C4");
    CHECK(s.part().notes.empty());
}

TEST_CASE("A drag of a note continues after an undo") { // F6
    Page s({note(4)});
    s.select(4);
    auto& velocity = s.control("Velocity of C4");
    s.startDrag(velocity, -4);
    s.undo();
    REQUIRE(s.part().notes[0].velocity == 0.8);
    velocity.mouseDrag(mouseAt(velocity, {5.0f, 55.0f}, {5.0f, 5.0f}));
    s.endDrag(velocity);
    CHECK(s.part().notes[0].velocity < 0.6);
    CHECK(velocity.valueText() == juce::String(juce::roundToInt(s.part().notes[0].velocity * 100.0)) + " %");
}

TEST_CASE("The rows of two equal notes show the notes of the step after a drag") { // F6
    Page s({note(4), note(4)});
    s.select(4);
    std::vector<ValueControl*> rows;
    for (auto* control : findAll<ValueControl>(s.page()))
        if (control->getTitle() == "Velocity of C4")
            rows.push_back(control);
    REQUIRE(rows.size() == 2);
    s.startDrag(*rows[1], -4);
    s.update();
    s.endDrag(*rows[1]);
    for (std::size_t i = 0; i < rows.size(); ++i)
        CHECK(rows[i]->valueText() ==
              juce::String(juce::roundToInt(s.part().notes[i].velocity * 100.0)) + " %");
    CHECK(s.part().notes[0].velocity != s.part().notes[1].velocity);
}

TEST_CASE("An update of the page does not take back a choice in a list") { // F6
    Page s({note(4), note(5)});
    s.select(4);
    auto& rate = s.box("Retrig of step 5");
    auto& condition = s.box("Condition of step 5");
    const auto automate = [&](float value) {
        s.parameter(0, SessionController::Param::knob1).setValue(value);
        s.sidePanel().setView(s.sessionView()); // before the message of the list
    };
    rate.setSelectedItemIndex(3); // as the menu does it: JUCE sends the choice later
    automate(0.2f);
    s.update();
    CHECK(s.settings(4).retrig == Retrig{kRetrigRates[2], 1, 0.0});
    CHECK(rate.getSelectedItemIndex() == 3);
    condition.setSelectedItemIndex(1);
    automate(0.3f);
    s.update();
    CHECK(s.settings(4).condition == StepCondition());

    // The choice is for the step that the user saw.
    rate.setSelectedItemIndex(1);
    s.actions().selectStep(5);
    s.sidePanel().setView(s.sessionView());
    s.update();
    CHECK(s.settings(5) == settingsAt(5));
    CHECK(rate.getText() == "Off");
}

// --- pictures ---

namespace {

/// The brightness of the picture of the keyboard, without its colours.
float brightnessAt(const juce::Image& picture, int x, int y) {
    const auto colour = picture.getPixelAt(x, y);
    const auto linear = [](float part) {
        return part <= 0.04045f ? part / 12.92f : std::pow((part + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * linear(colour.getFloatRed()) + 0.7152f * linear(colour.getFloatGreen()) +
           0.0722f * linear(colour.getFloatBlue());
}

} // namespace

TEST_CASE("A key with a note is clear without its colour") { // F6, U6
    NoteKeyboard keys;
    keys.setSize(210, 48);
    keys.showPitch(60);
    const auto picture = [&] { return keys.createComponentSnapshot(keys.getLocalBounds(), true, 1.0f); };
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        CAPTURE(slot);
        keys.setAccentColour(theme::slotColour(slot));
        for (const int pitch : {64, 66}) { // a white key and a black key
            keys.setNotes({});
            const auto without = picture();
            keys.setNotes({note(4, pitch)});
            const auto with = picture();
            int clear = 0; // pixels with a contrast of 3:1 or more
            for (int y = 0; y < with.getHeight(); ++y)
                for (int x = 0; x < with.getWidth(); ++x) {
                    const float a = brightnessAt(with, x, y) + 0.05f;
                    const float b = brightnessAt(without, x, y) + 0.05f;
                    if (std::max(a, b) >= 3.0f * std::min(a, b))
                        ++clear;
                }
            CHECK(clear > 60);
        }
    }
}

TEST_CASE("The keyboard shows the scale, its root and the notes") { // F6, U6
    NoteKeyboard keys;
    keys.setSize(210, 48);
    keys.showPitch(60);
    const auto pictureWith = [&](const Scale& scale, const std::vector<Note>& notes) {
        keys.setScale(scale);
        keys.setNotes(notes);
        return pictureOf(keys);
    };
    const Scale minor;
    Scale otherRoot = minor;
    otherRoot.root = (minor.root + 3) % 12; // Eb major has the notes of C minor
    otherRoot.type = ScaleType::major;
    Scale otherType = minor;
    otherType.type = ScaleType::major;
    REQUIRE(minor.type == ScaleType::minor);
    const std::vector<juce::MemoryBlock> pictures{
        pictureWith(minor, {}), pictureWith(otherRoot, {}), pictureWith(otherType, {}),
        pictureWith(minor, {note(4, 60)}), pictureWith(minor, {note(4, 60), note(4, 63)})};
    for (std::size_t i = 0; i < pictures.size(); ++i)
        for (std::size_t k = i + 1; k < pictures.size(); ++k) {
            CAPTURE(i, k);
            CHECK_FALSE(pictures[i] == pictures[k]);
        }
}

// --- layout and focus ---

TEST_CASE("The knobs have the same place on both pages, and no parts overlap") { // F6, U8
    using WindowSize = juce::Point<int>;
    const auto size = GENERATE(WindowSize(800, 512), WindowSize(1180, 756), WindowSize(1600, 1024));
    const bool isPitched = GENERATE(true, false);
    const bool hasMoreRows = GENERATE(false, true); // the checkboxes of F4, and a message
    Page s({note(4), note(4, 64)}, 32);
    s.change([&](Session& session) {
        session.tracks[0].adapt = hasMoreRows;
        Part& part = session.tracks[0].versions[0].part;
        part.pitched = isPitched;
        StepSettings settings = settingsAt(4);
        settings.condition = StepCondition{StepCondition::Kind::ratio, 50, 1, 2, false};
        part.stepSettings = {settings};
    });
    if (hasMoreRows)
        s.processor->editSession(
            [](SessionController& c) { c.importPart(c.session().tracks[0].id, "no track"); });
    s.waitUntilIdle();
    s.editor.setSize(size.x, size.y);
    s.update();
    const auto places = [&] {
        std::vector<juce::Rectangle<int>> all;
        for (auto* knob : findAll<KnobControl>(s.sidePanel()))
            if (isVisibleIn(s.editor, *knob))
                all.push_back(s.editor.getLocalArea(knob, knob->getLocalBounds()));
        return all;
    };
    const auto onTrackPage = places();
    REQUIRE(onTrackPage.size() == static_cast<std::size_t>(kKnobsPerPage));
    s.select(4);
    CHECK(places() == onTrackPage);

    std::vector<juce::Component*> parts;
    for (auto* part : s.page().getChildren())
        if (part->isVisible())
            parts.push_back(part);
    CHECK(parts.size() == (isPitched ? 27 : 25));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        CAPTURE(i, parts[i]->getTitle().toStdString(), parts[i]->getBounds().toString().toStdString());
        CHECK(s.page().getLocalBounds().contains(parts[i]->getBounds()));
        CHECK_FALSE(parts[i]->getBounds().isEmpty());
        for (std::size_t k = i + 1; k < parts.size(); ++k)
            CHECK_FALSE(parts[i]->getBounds().intersects(parts[k]->getBounds()));
    }
    CHECK(findAll<juce::Viewport>(s.page()).front()->getHeight() >= 88); // four notes
}

TEST_CASE("The keyboard focus stays on a control when its page or its part goes away") { // F6, U6
    StepSettings settings = settingsAt(4);
    settings.retrig = Retrig();
    settings.condition = StepCondition();
    Page s({note(4)});
    settings.values[0] = s.part().knobs[0].min;
    s.changePart([&](Part& part) { part.stepSettings = {settings}; });
    s.select(4);
    FakeWindow window(s.editor);
    window.activate();
    const auto pressOn = [&](juce::Component& part) {
        part.grabKeyboardFocus();
        REQUIRE(part.hasKeyboardFocus(false));
        window.press(juce::KeyPress::returnKey);
    };
    pressOn(*findButton(s.knob(0), "Reset"));
    CHECK(s.knob(0).hasKeyboardFocus(false));
    s.undo();
    pressOn(*findButton(s.page(), "Reset all"));
    CHECK(s.knob(0).hasKeyboardFocus(true));
    pressOn(*findButton(s.page(), "Remove C4"));
    CHECK(s.keyboard().hasKeyboardFocus(false));
    s.undo();
    pressOn(*findButton(s.page(), "Remove notes"));
    CHECK(s.find<juce::ToggleButton>("Step on, step 5").hasKeyboardFocus(false));

    s.control("Fade of the retrig of step 5").grabKeyboardFocus();
    s.actions().editPattern(s.view(), 0,
                            [](PatternData& data, const Scale&) { return setRetrig(data, 4, std::nullopt); });
    s.update();
    CHECK(s.box("Retrig of step 5").hasKeyboardFocus(true));
    s.control("Probability of step 5").grabKeyboardFocus();
    s.actions().editPattern(s.view(), 0, [](PatternData& data, const Scale&) {
        return setCondition(data, 4, std::nullopt);
    });
    s.update();
    CHECK(s.box("Condition of step 5").hasKeyboardFocus(true));

    s.knob(2).grabKeyboardFocus();
    s.actions().selectStep(-1);
    s.update();
    CHECK(findAll<KnobControl>(s.sidePanel())[2]->hasKeyboardFocus(false));
    s.actions().selectStep(4);
    s.update();
    CHECK(s.knob(2).hasKeyboardFocus(false));
    pressOn(*findButton(s.page(), "Track"));
    CHECK(findAll<KnobControl>(s.sidePanel())[0]->hasKeyboardFocus(false));
}

TEST_CASE("The Tab key reaches each control of the page and scrolls to it") { // F6, U6
    std::vector<Note> notes;
    for (int i = 0; i < 9; ++i)
        notes.push_back(note(4, 50 + i));
    Page s(notes);
    s.editor.setSize(800, 512);
    s.select(4);
    FakeWindow window(s.editor);
    window.activate();
    findButton(s.page(), "Track")->grabKeyboardFocus();
    std::vector<juce::String> titles;
    for (int i = 0; i < 80 && s.page().hasKeyboardFocus(true); ++i) {
        const auto* focused = juce::Component::getCurrentlyFocusedComponent();
        titles.push_back(focused->getTitle());
        CAPTURE(titles.back().toStdString());
        CHECK(titles.back().isNotEmpty()); // a screen reader has a name for each stop
        // The part of the component that no viewport cuts.
        auto shown = focused->getLocalBounds();
        for (auto* p = focused->getParentComponent(); p != &s.editor; p = p->getParentComponent())
            shown = shown.getIntersection(focused->getLocalArea(p, p->getLocalBounds()));
        CAPTURE(shown.toString().toStdString(), focused->getLocalBounds().toString().toStdString());
        CHECK(shown == focused->getLocalBounds());
        window.press(juce::KeyPress::tabKey);
    }
    for (const char* title : {"Back to the track", "Step on, step 5", "Notes of step 5", "Velocity of A#3",
                              "Remove A#3", "Shift of step 5", "Retrig of step 5", "Condition of step 5"})
        CHECK(std::find(titles.begin(), titles.end(), title) != titles.end());
}
