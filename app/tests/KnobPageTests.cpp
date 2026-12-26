// The knob pages in the interface (F7, requirements U2, U4, U6 to U8, K3 to K5, H6), without a window on the
// screen.
#include "FakeWindow.h"
#include "SequencerTestSupport.h"
#include "SixteenKnobs.h"
#include "ui/KnobPageText.h"
#include "ui/Theme.h"
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <stdexcept>

using Catch::Approx;
using namespace octet;
using namespace octet::test;
using Param = PluginProcessor::Param;

namespace {

constexpr juce::Point<float> kStart{10.0f, 10.0f};

void startDrag(ValueControl& control) {
    control.mouseDown(mouseAt(control, kStart, kStart));
    control.mouseDrag(mouseAt(control, {10.0f, -10.0f}, kStart));
}
void moveOn(ValueControl& control) {
    control.mouseDrag(mouseAt(control, {10.0f, -30.0f}, kStart));
}
void release(ValueControl& control) {
    control.mouseUp(mouseAt(control, {10.0f, -30.0f}, kStart));
}

/// The first three tracks have 16 knobs, and the fourth has an old sound.
struct Rig : Sequencer {
    static constexpr std::size_t kOldTrack = 3;

    explicit Rig(const std::vector<StepSettings>& settings = {}) : Sequencer({note(4)}) {
        change([&](Session& session) {
            for (std::size_t i = 0; i < kOldTrack; ++i)
                session.tracks[i].versions[0].part.knobs = makeSixteenKnobs();
            session.tracks[0].versions[0].part.stepSettings = settings;
            Part& old = session.tracks[kOldTrack].versions[0].part;
            old.code = {{"voice", "aL oscili 0.2 * kK1, iFreq\naR = aL"}, {"fx", ""}};
            old.knobs = KnobList();
            for (Knob& knob : old.knobs)
                knob = {"Tone", 0.0, 1.0, 0.5, 0.5, "%"};
        });
    }
    template <typename Change> void changePart(std::size_t track, Change&& action) {
        change([&](Session& session) { action(session.tracks[track].versions.back().part); });
    }

    std::uint64_t id(std::size_t track = 0) const { return session().tracks[track].id; }
    TrackPad& pad(std::size_t track = 0) { return padOf(editor, id(track)); }
    KnobPageStrip& pageStrip(std::size_t track = 0) { return *findAll<KnobPageStrip>(pad(track)).front(); }
    KnobControl& padKnob(std::size_t index, std::size_t track = 0) {
        return *findAll<KnobControl>(pad(track))[index];
    }
    /// The large knobs on the page that shows.
    KnobControl& largeKnob(std::size_t index) {
        std::vector<KnobControl*> shown;
        for (auto* knob : findAll<KnobControl>(sidePanel()))
            if (isVisibleIn(editor, *knob))
                shown.push_back(knob);
        REQUIRE(shown.size() == static_cast<std::size_t>(kKnobsPerPage));
        return *shown[index];
    }
    KnobPageButtons& row() {
        for (auto* row : findAll<KnobPageButtons>(sidePanel()))
            if (isVisibleIn(editor, *row))
                return *row;
        FAIL("No row of the knob pages shows.");
        throw std::logic_error("no row");
    }
    juce::Button& button(KnobPage page) {
        for (auto* found : findAll<juce::Button>(row()))
            if (found->getButtonText() == nameOf(page))
                return *found;
        FAIL("The button is missing.");
        throw std::logic_error("no button");
    }
    void select(std::size_t track) {
        actions().select(id(track));
        update();
    }
    void show(KnobPage page, std::size_t track = 0) { actions().selectKnobPage(id(track), page); }
    void clickCell(KnobPageStrip& strip, KnobPage page) {
        const float width = static_cast<float>(strip.getWidth()) / 4.0f;
        const juce::Point<float> place((static_cast<float>(page) + 0.5f) * width, 5.0f);
        strip.mouseUp(mouseAt(strip, place, place));
        update();
    }
    static juce::String describe(juce::Component& part) {
        return part.createAccessibilityHandler()->getTitle();
    }
    int parameterIndex(Param kind, int slot = 0) const { return parameter(slot, kind).getParameterIndex(); }
};

StepSettings withValues(int step, std::initializer_list<std::size_t> knobs) {
    const auto normal = makeSixteenKnobs();
    StepSettings settings;
    settings.step = step;
    for (const auto knob : knobs)
        settings.values[knob] = normal[knob].max;
    return settings;
}

/// One of the five parts with 16 knobs in tests/csound/knob-pages.
std::string readPastedPart(const juce::String& name) {
    const auto folder = juce::File(OCTET_SOURCE_DIR).getChildFile("tests/csound/knob-pages");
    const auto text = folder.getChildFile(name + ".json").loadFileAsString();
    REQUIRE(text.isNotEmpty());
    return text.toStdString();
}

juce::String focusedTitle() {
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr ? focused->getTitle() : juce::String();
}

} // namespace

// --- selection ---

TEST_CASE("Each track has its own knob page, and the pad and the side panel agree") { // F7
    Rig rig;
    rig.log.clear();
    rig.clickCell(rig.pageStrip(1), KnobPage::filter);
    CHECK(rig.actions().selected() == rig.id(1)); // as a click on the knob
    CHECK(rig.actions().knobPage(rig.id(0)) == KnobPage::texture);
    const auto knobs = makeSixteenKnobs();
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(rig.padKnob(i).getTitle().startsWith(juce::String(knobs[i].label)));
        CHECK(rig.padKnob(i, 1).getTitle().startsWith(juce::String(knobs[12 + i].label)));
        CHECK(rig.largeKnob(i).getTitle() == rig.padKnob(i, 1).getTitle());
        CHECK(rig.padKnob(i, 1).position() == Approx(knobs[12 + i].toNormalised(knobs[12 + i].value)));
    }
    click(rig.sidePanel(), "Knob page Shape, track 2");
    CHECK(rig.actions().knobPage(rig.id(1)) == KnobPage::shape);
    CHECK(rig.padKnob(0, 1).getTitle() == "Attack, Shape, track 2");
    CHECK(rig.button(KnobPage::shape).getToggleState());
    CHECK_FALSE(rig.button(KnobPage::filter).getToggleState());
    rig.select(0);
    CHECK(rig.button(KnobPage::texture).getToggleState());
    // The project did not change, and the host heard nothing (H6).
    CHECK(rig.log.projectChanges == 0);
    CHECK(rig.log.values.empty());
    CHECK(rig.log.gestures.empty());
}

TEST_CASE("A knob on each knob page moves its own parameter") { // F7, K4, K5
    Rig rig;
    const auto page = GENERATE(KnobPage::texture, KnobPage::shape, KnobPage::effects, KnobPage::filter);
    const bool isOnPad = GENERATE(true, false);
    rig.show(page);
    const int index = firstKnobOf(makeSixteenKnobs(), page) + 2;
    auto& knob = isOnPad ? rig.padKnob(2) : rig.largeKnob(2);
    rig.log.clear();
    startDrag(knob);
    release(knob);
    rig.update();
    const auto number = std::to_string(rig.parameterIndex(TrackActions::knobParam(index)));
    CHECK(rig.log.gestures == std::vector<std::string>{"begin " + number, "end " + number});
    const Part part = rig.part();
    for (std::size_t i = 0; i < part.knobs.size(); ++i) {
        CHECK(part.knobs[i].locked == (static_cast<int>(i) == index));
        CHECK((part.knobs[i].value != makeSixteenKnobs()[i].value) == (static_cast<int>(i) == index));
    }
    CHECK(rig.padKnob(2).position() == Approx(rig.largeKnob(2).position()));
    CHECK(pressKey(knob, juce::KeyPress('l'))); // the lock and the reset are also for this knob
    CHECK(pressKey(knob, juce::KeyPress(juce::KeyPress::backspaceKey)));
    rig.update();
    CHECK_FALSE(rig.part().knobs[static_cast<std::size_t>(index)].locked);
    CHECK(rig.part().knobs[static_cast<std::size_t>(index)].value ==
          Approx(makeSixteenKnobs()[static_cast<std::size_t>(index)].def));
}

TEST_CASE("A copy and a track that comes back have the knob page of the track") { // F7, T2
    Rig rig;
    rig.show(KnobPage::effects, 1);
    rig.actions().duplicate(rig.id(1));
    rig.update();
    const auto copy = rig.actions().selected();
    REQUIRE(copy != rig.id(1));
    CHECK(rig.actions().knobPage(copy) == KnobPage::effects);
    rig.show(KnobPage::shape, 1);
    CHECK(rig.actions().knobPage(copy) == KnobPage::effects);

    const auto removed = rig.id(1);
    rig.actions().remove(removed);
    rig.update();
    rig.actions().undo();
    rig.update();
    CHECK(rig.actions().knobPage(removed) == KnobPage::shape);
    CHECK(padOf(rig.editor, removed).getTitle().contains("Shape knobs"));

    rig.actions().addTrack();
    CHECK(rig.actions().knobPage(rig.actions().selected()) == KnobPage::texture);
}

TEST_CASE("The knob page stays while an old sound plays, and a new window shows Texture") { // F7, H6
    Rig rig;
    rig.show(KnobPage::filter);
    rig.changePart(0, [](Part& part) {
        part.knobs = KnobList();
        for (Knob& knob : part.knobs)
            knob = {"Tone", 0.0, 1.0, 0.5, 0.5, "%"};
    });
    CHECK(rig.padKnob(0).getTitle() == "Tone, track 1");
    rig.changePart(0, [](Part& part) { part.knobs = makeSixteenKnobs(); });
    CHECK(rig.padKnob(0).getTitle() == "Cutoff, Filter, track 1");

    rig.closeEditor();
    auto& editor = dynamic_cast<PluginEditor&>(rig.openEditor());
    CHECK(editor.actions().knobPage(rig.id()) == KnobPage::texture);
}

TEST_CASE("The five pasted parts show the knobs of their knob pages") { // F7
    const auto* name = GENERATE("bass", "drums", "glide", "pad", "pluck");
    OpenEditor host;
    const auto text = readPastedPart(name);
    const auto id = host.session().tracks[0].id;
    host.processor->editSession([&](SessionController& c) { c.importPart(id, text); });
    REQUIRE(runUntil([&] { return host.session().tracks[0].versions.size() == 2; }));
    host.waitUntilIdle();
    host.update();
    const auto knobs = host.session().tracks[0].current()->part.knobs;
    REQUIRE(knobs.hasPages());
    auto& actions = dynamic_cast<PluginEditor&>(host.editor).actions();
    for (const auto page : kKnobPages) {
        actions.selectKnobPage(id, page);
        for (int i = 0; i < kKnobsPerPage; ++i) {
            const auto& knob = knobs[static_cast<std::size_t>(firstKnobOf(knobs, page) + i)];
            CHECK(findAll<KnobControl>(padOf(host.editor, id))[static_cast<std::size_t>(i)]->getTitle() ==
                  juce::String(knob.label) + ", " + nameOf(page) + ", track 1");
        }
    }
}

// --- keys ---

TEST_CASE("The keys 1 to 4 on a pad and on each of its controls show a knob page") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    rig.select(1);
    std::vector<juce::Component*> places{&rig.pad(), &rig.pageStrip(), &rig.padKnob(2),
                                         findButton(rig.pad(), "Solo track 1"),
                                         findAll<StepStrip>(rig.pad()).front(),
                                         findAll<BarStrip>(rig.pad()).front()};
    for (auto* fader : findAll<Fader>(rig.pad()))
        places.push_back(fader);
    REQUIRE(places.size() == 7);
    for (auto* place : places) {
        CAPTURE(place->getTitle().toStdString());
        rig.show(KnobPage::texture);
        place->grabKeyboardFocus();
        REQUIRE(place->hasKeyboardFocus(false));
        for (const int digit : {2, 3, 4, 1}) {
            window.press('0' + digit);
            CHECK(rig.actions().knobPage(rig.id()) == kKnobPages[static_cast<std::size_t>(digit - 1)]);
            CHECK(place->hasKeyboardFocus(false));
        }
        for (const int modifier : {juce::ModifierKeys::commandModifier, juce::ModifierKeys::shiftModifier,
                                   juce::ModifierKeys::altModifier, juce::ModifierKeys::ctrlModifier})
            window.press('3', modifier);
        window.press('5');
        window.press(juce::KeyPress::numberPad3); // the transport of some hosts
        CHECK(rig.actions().knobPage(rig.id()) == KnobPage::texture);
    }
    CHECK(rig.actions().selected() == rig.id(1)); // the keys do not select the track
    CHECK(rig.actions().knobPage(rig.id(1)) == KnobPage::texture);
}

TEST_CASE("The keys 1 to 4 on the large knobs and the buttons show a knob page") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    if (GENERATE(false, true)) {
        rig.actions().selectStep(4);
        rig.update();
    }
    rig.largeKnob(1).grabKeyboardFocus();
    window.press('4');
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::filter);
    CHECK(rig.largeKnob(1).hasKeyboardFocus(false));
    CHECK(focusedTitle().startsWith("Reso"));

    rig.button(KnobPage::filter).grabKeyboardFocus();
    window.press('2');
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::shape);
    CHECK(rig.button(KnobPage::shape).hasKeyboardFocus(false)); // the focus goes to the new button
    rig.button(KnobPage::effects).grabKeyboardFocus();
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::shape);
    window.press(juce::KeyPress::returnKey);
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::effects);
    CHECK(rig.button(KnobPage::effects).hasKeyboardFocus(false));
}

TEST_CASE("The digits stay digits in a text field, and other controls leave them to the host") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    const auto type = [&] {
        auto* peer = window.getPeer();
        const bool isUsed = peer->handleKeyPress(juce::KeyPress('2', juce::ModifierKeys(), '2'));
        rig.update();
        CHECK(rig.actions().knobPage(rig.id()) == KnobPage::texture);
        return isUsed;
    };
    for (auto* knob : {&rig.padKnob(0), &rig.largeKnob(0)}) {
        knob->showValueEditor();
        auto* field = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent());
        REQUIRE(field != nullptr);
        CHECK(type());
        CHECK(field->getText() == "2");
        window.press(juce::KeyPress::escapeKey);
    }
    auto* prompt = findAll<juce::TextEditor>(*findAll<PromptSection>(rig.sidePanel()).front()).front();
    prompt->grabKeyboardFocus();
    REQUIRE(prompt->hasKeyboardFocus(false));
    CHECK(type());
    CHECK(prompt->getText().containsChar('2'));

    findButton(rig.sidePanel(), "Copy track")->grabKeyboardFocus();
    CHECK_FALSE(type());
    rig.strip().grabKeyboardFocus();
    CHECK_FALSE(type());
}

TEST_CASE("Without knob pages the digits do nothing, and the host does not get them") { // F7
    Rig rig;
    if (GENERATE(true, false))
        rig.select(Rig::kOldTrack);
    else {
        rig.actions().addTrack();
        rig.update();
    }
    const auto track = rig.actions().selected();
    CHECK(pressKey(padOf(rig.editor, track), juce::KeyPress('3')));
    CHECK(rig.actions().knobPage(track) == KnobPage::texture);
}

TEST_CASE("Return on the strip shows the knob page at the cursor and selects the track") { // F7, U6
    Rig rig;
    auto& strip = rig.pageStrip(1);
    CHECK(rig.actions().selected() == rig.id(0));
    CHECK(pressKey(strip, juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(pressKey(strip, juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(rig.describe(strip) == "Knob pages, track 2, Effects");
    CHECK(rig.actions().knobPage(rig.id(1)) == KnobPage::texture); // only the cursor moved
    CHECK(rig.actions().selected() == rig.id(0));
    CHECK(pressKey(strip, juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(rig.actions().knobPage(rig.id(1)) == KnobPage::effects);
    CHECK(rig.actions().selected() == rig.id(1));
    CHECK(rig.describe(strip) == "Knob pages, track 2, Effects, shown");
    rig.show(KnobPage::shape, 1); // the cursor goes to the knob page that shows
    CHECK(rig.describe(strip) == "Knob pages, track 2, Shape, shown");
}

TEST_CASE("The strip is one stop of the Tab key, and the buttons are four") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    rig.pad().grabKeyboardFocus();
    juce::StringArray stops;
    for (int i = 0; i < 12; ++i) {
        stops.add(focusedTitle());
        window.press(juce::KeyPress::tabKey);
    }
    const int strip = stops.indexOf("Knob pages, track 1");
    REQUIRE(strip > 0);
    CHECK(stops[strip + 1].startsWith("Wave"));

    findButton(rig.sidePanel(), "Presets")->grabKeyboardFocus();
    stops.clear();
    for (int i = 0; i < 6; ++i) {
        stops.add(focusedTitle());
        window.press(juce::KeyPress::tabKey);
    }
    const int first = stops.indexOf("Knob page Texture, track 1");
    REQUIRE(first > 0);
    CHECK(stops[first + 1] == "Knob page Shape, track 1");
    CHECK(stops[first + 2] == "Knob page Effects, track 1");
    CHECK(stops[first + 3] == "Knob page Filter, track 1");
    CHECK(stops[first + 4].startsWith("Wave"));
}

// --- focus and names ---

TEST_CASE("The control with the focus sends its new name") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    std::vector<juce::String> names;
    rig.actions().onNewTitle = [&](juce::Component& part) { names.push_back(part.getTitle()); };
    rig.pad().grabKeyboardFocus();
    window.press('4');
    REQUIRE(names.size() == 1);
    CHECK(names.back().contains("Filter knobs"));
    window.press('4'); // no change
    CHECK(names.size() == 1);
    rig.padKnob(0).grabKeyboardFocus();
    window.press('2');
    REQUIRE(names.size() == 2);
    CHECK(names.back() == "Attack, Shape, track 1");
    rig.largeKnob(0).grabKeyboardFocus();
    window.press('3');
    REQUIRE(names.size() == 3);
    CHECK(names.back() == "Drive, Effects, track 1");
    findButton(rig.pad(), "Mute track 1")->grabKeyboardFocus();
    window.press('1');
    CHECK(names.size() == 3); // this name stays
}

TEST_CASE("A screen reader gets the names, the locks and the step values of the knob pages") { // F7, U6
    Rig rig({withValues(1, {12}), withValues(4, {12, 13}), withValues(9, {0, 13})});
    rig.changePart(0, [](Part& part) {
        for (const std::size_t knob : {12, 15, 4})
            part.knobs[knob].locked = true;
    });
    const auto title = juce::String(rig.part().title);
    const auto state = rig.sessionView().tracks[0].state;
    rig.show(KnobPage::filter);
    CHECK(rig.pad().getTitle() == "Track 1, " + title + ", " + state + ", Filter knobs, selected");
    CHECK(rig.describe(rig.pageStrip()) ==
          "Knob pages, track 1, Filter, shown, 2 locked knobs, 3 steps with values");
    CHECK(rig.describe(rig.button(KnobPage::filter)) ==
          "Knob page Filter, track 1, 2 locked knobs, 3 steps with values");
    CHECK(rig.describe(rig.button(KnobPage::shape)) == "Knob page Shape, track 1, 1 locked knob");
    CHECK(rig.describe(rig.button(KnobPage::texture)) == "Knob page Texture, track 1, 1 step with values");
    CHECK(rig.describe(rig.button(KnobPage::effects)) == "Knob page Effects, track 1");
    juce::Component& filter = rig.button(KnobPage::filter);
    const auto handler = filter.createAccessibilityHandler();
    CHECK(handler->getRole() == juce::AccessibilityRole::radioButton);
    CHECK(handler->getCurrentState().isChecked());
    CHECK(rig.padKnob(0).getTitle() == "Cutoff, Filter, track 1, locked");

    CHECK(rig.pageStrip().tooltipOf(3) == "Shows the filter knobs of this track. Keys 1 to 4. "
                                          "2 knobs are locked. 3 steps have their own value.");
    CHECK(rig.button(KnobPage::shape).getTooltip() ==
          "Shows the shape knobs of this track. Keys 1 to 4. 1 knob is locked.");
    CHECK(rig.button(KnobPage::texture).getTooltip() ==
          "Shows the texture knobs of this track. Keys 1 to 4. 1 step has its own value.");

    // An old sound has the names of before.
    rig.select(Rig::kOldTrack);
    CHECK_FALSE(rig.pad(Rig::kOldTrack).getTitle().contains("knobs"));
    CHECK(rig.padKnob(0, Rig::kOldTrack).getTitle() == "Tone, track 4");
}

TEST_CASE("Steps after the last page of the track give no mark") { // F7, F6
    Rig rig({withValues(4, {12}), withValues(20, {12})});
    CHECK(rig.sessionView().tracks[0].knobPages[3].stepsWithValue == 1);
}

TEST_CASE("The focus stays when the strip and the buttons go away") { // F7, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    const bool isEmpty = GENERATE(false, true);
    const bool isOnPad = GENERATE(true, false);
    const auto removeSound = [&] {
        rig.change([&](Session& session) {
            auto& track = session.tracks[0];
            if (isEmpty) {
                track.versions.clear();
                track.currentVersion = -1;
            } else {
                track.versions[0].part.knobs = KnobList();
                for (Knob& knob : track.versions[0].part.knobs)
                    knob = {"Tone", 0.0, 1.0, 0.5, 0.5, "%"};
            }
        });
        rig.update();
    };
    (isOnPad ? static_cast<juce::Component&>(rig.pageStrip()) : rig.button(KnobPage::filter))
        .grabKeyboardFocus();
    REQUIRE(focusedTitle().startsWith("Knob page"));
    removeSound();
    CHECK_FALSE(rig.pageStrip().isVisible());
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    REQUIRE(focused != nullptr);
    if (isEmpty && isOnPad)
        CHECK(focused == &rig.pad());
    else if (isEmpty)
        CHECK(dynamic_cast<const juce::TextEditor*>(focused) != nullptr);
    else
        CHECK(focused == (isOnPad ? &rig.padKnob(0) : &rig.largeKnob(0)));
}

TEST_CASE("The focus goes to the same button between the pages Track and Step") { // F7, F6, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    rig.button(KnobPage::effects).grabKeyboardFocus();
    rig.actions().selectStep(4);
    rig.update();
    CHECK(rig.button(KnobPage::effects).hasKeyboardFocus(false));
    CHECK(rig.button(KnobPage::effects).isShowing());
    rig.actions().selectStep(-1);
    rig.update();
    CHECK(rig.button(KnobPage::effects).hasKeyboardFocus(false));
    CHECK(rig.button(KnobPage::effects).isShowing());
}

// --- drags and values that change ---

TEST_CASE("A new knob page during a drag ends the gesture on the first parameter") { // F7, K5, U7
    Rig rig;
    auto& knob = GENERATE(true, false) ? rig.padKnob(0) : rig.largeKnob(0);
    rig.log.clear();
    startDrag(knob);
    const Part before = rig.part();
    CHECK(before.knobs[0].value != makeSixteenKnobs()[0].value);
    rig.show(KnobPage::filter);
    moveOn(knob);
    release(knob);
    rig.update();
    CHECK(rig.part() == before); // not the knob that is now at this place
    const auto number = std::to_string(rig.parameterIndex(Param::knob1));
    CHECK(rig.log.gestures == std::vector<std::string>{"begin " + number, "end " + number});
}

TEST_CASE("A new knob page ends a value field, and a drag of the volume continues") { // F7, U7
    Rig rig;
    rig.padKnob(0).showValueEditor();
    findAll<juce::TextEditor>(rig.padKnob(0)).front()->setText("90", false);
    rig.show(KnobPage::filter);
    for (auto* field : findAll<juce::TextEditor>(rig.padKnob(0)))
        CHECK_FALSE(field->isVisible());
    CHECK(rig.part().knobs == makeSixteenKnobs());

    auto& volume = *findAll<Fader>(rig.pad()).front();
    rig.log.clear();
    startDrag(volume);
    rig.show(KnobPage::shape);
    CHECK(rig.log.gestures.size() == 1);
    release(volume);
    CHECK(rig.log.gestures.size() == 2);
}

TEST_CASE("A new version during a drag of a knob ends the drag") { // F7, U7
    Rig rig;
    auto& knob = GENERATE(true, false) ? rig.padKnob(0) : rig.largeKnob(0);
    rig.log.clear();
    startDrag(knob);
    rig.processor->editSession([id = rig.id(), text = readPastedPart("bass")](SessionController& c) {
        c.importPart(id, text);
    });
    REQUIRE(runUntil([&] { return rig.session().tracks[0].versions.size() == 2; }));
    rig.waitUntilIdle();
    rig.update();
    const Part before = rig.part();
    CHECK(rig.log.gestures.size() == 2);
    moveOn(knob);
    release(knob);
    CHECK(rig.part() == before);
}

TEST_CASE("A knob of the version before does not move a knob of a new version") { // F7, K4
    // The timer of the processor changes the version, and the editor shows it only with its next update.
    Rig rig;
    const auto track = Rig::kOldTrack;
    rig.select(track);
    auto& knob = GENERATE(true, false) ? rig.padKnob(0, track) : rig.largeKnob(0);
    const auto playNew = [&] {
        rig.processor->gate().edit([&, text = readPastedPart("bass")](SessionController& c) {
            c.importPart(rig.id(track), text);
            c.waitUntilIdle();
        });
        REQUIRE(rig.part(track).knobs.size() == kKnobCount);
        return rig.part(track);
    };
    Part expected;
    SECTION("a drag") {
        startDrag(knob);
        expected = playNew();
        moveOn(knob);
        CHECK(rig.part(track) == expected); // also no lock
        release(knob);
    }
    SECTION("a value field") {
        knob.showValueEditor();
        auto& field = *findAll<juce::TextEditor>(knob).front();
        field.setText("90", juce::dontSendNotification);
        expected = playNew();
        field.onReturnKey();
    }
    SECTION("the reset") {
        startDrag(knob);
        release(knob);
        expected = playNew();
        CHECK(pressKey(knob, juce::KeyPress(juce::KeyPress::backspaceKey)));
    }
    SECTION("the lock") {
        expected = playNew();
        CHECK(pressKey(knob, juce::KeyPress('l')));
    }
    CHECK(rig.part(track) == expected);
    rig.update();
    CHECK(rig.part(track) == expected);
    startDrag(knob); // the new knob works
    release(knob);
    CHECK(rig.part(track).knobs[0].locked);
}

TEST_CASE("The host moves a knob on a hidden knob page, and nothing needs a new picture") { // F7, K5
    Rig rig;
    FakeWindow window(rig.editor);
    const auto cutoff = [&] {
        const Knob knob = rig.part().knobs[12];
        return knob.toNormalised(knob.value);
    };
    rig.update();
    window.repainted.clear();
    rig.parameter(0, Param::knob13).setValue(0.9f);
    REQUIRE(runUntil([&] { return cutoff() > 0.8; }));
    rig.update();
    CHECK(window.repainted.isEmpty());
    rig.show(KnobPage::filter);
    CHECK(rig.padKnob(0).position() == Approx(0.9).margin(1e-4));
    CHECK(rig.largeKnob(0).position() == Approx(0.9).margin(1e-4));
    CHECK_FALSE(rig.part().knobs[12].locked);

    // A knob that shows repaints only itself, on the pad and in the side panel.
    rig.update();
    window.repainted.clear();
    rig.parameter(0, Param::knob13).setValue(0.4f);
    REQUIRE(runUntil([&] { return cutoff() < 0.5; }));
    rig.update();
    CHECK_FALSE(window.repainted.isEmpty());
    for (auto* knob : {&rig.padKnob(0), &rig.largeKnob(0)})
        window.repainted.subtract(window.getLocalArea(knob, knob->getLocalBounds()));
    CHECK(window.repainted.isEmpty());
}

TEST_CASE("A new knob page repaints only the knobs, the strip and the buttons") { // F7
    Rig rig;
    FakeWindow window(rig.editor);
    rig.update();
    window.repainted.clear();
    rig.show(KnobPage::filter);
    rig.update();
    CHECK_FALSE(window.repainted.isEmpty());
    std::vector<juce::Component*> parts{&rig.pageStrip(), &rig.row()};
    for (std::size_t i = 0; i < 4; ++i) {
        parts.push_back(&rig.padKnob(i));
        parts.push_back(&rig.largeKnob(i));
    }
    for (auto* part : parts)
        window.repainted.subtract(window.getLocalArea(part, part->getLocalBounds()));
    CHECK(window.repainted.isEmpty());
}

// --- layout ---

namespace {

juce::Rectangle<int> placeOf(juce::Component& root, juce::Component& part) {
    return root.getLocalArea(&part, part.getLocalBounds());
}

} // namespace

TEST_CASE("The parts of a pad and of the side panel do not overlap, and the knobs keep their place") {
    // F7, U8
    using WindowSize = juce::Point<int>;
    const auto size = GENERATE(WindowSize(800, 512), WindowSize(1180, 756), WindowSize(1600, 1024));
    const int numTracks = GENERATE(1, 2, 16);
    CAPTURE(size.x, numTracks);
    Rig rig;
    rig.change([&](Session& session) {
        auto old = session.tracks[Rig::kOldTrack];
        auto next = session.tracks[0];
        session.tracks.resize(1);
        while (static_cast<int>(session.tracks.size()) < numTracks) {
            auto track = session.tracks.size() == 1 ? old : next;
            track.id = session.tracks.back().id + 1;
            track.slot = static_cast<int>(session.tracks.size());
            session.tracks.push_back(track);
        }
    });
    rig.editor.setSize(size.x, size.y);
    rig.update();
    auto& strip = rig.pageStrip();
    CHECK(strip.hasFullNames() == (size.x > 800));
    std::vector<juce::Component*> parts;
    for (auto* part : rig.pad().getChildren())
        if (part->isVisible())
            parts.push_back(part);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        CAPTURE(i, parts[i]->getTitle().toStdString(), parts[i]->getBounds().toString().toStdString());
        CHECK(rig.pad().getLocalBounds().contains(parts[i]->getBounds()));
        for (std::size_t k = i + 1; k < parts.size(); ++k)
            CHECK_FALSE(parts[i]->getBounds().intersects(parts[k]->getBounds()));
    }
    CHECK(strip.getHeight() == (rig.pad().getHeight() >= 230 ? 16 : 13));
    CHECK(strip.getBottom() + 2 == rig.padKnob(0).getY());
    if (numTracks > 1) { // the pad of an old sound has the same places
        CHECK_FALSE(rig.pageStrip(1).isVisible());
        for (std::size_t i = 0; i < 4; ++i)
            CHECK(rig.padKnob(i).getBounds() == rig.padKnob(i, 1).getBounds());
        CHECK(findAll<StepStrip>(rig.pad(0)).front()->getBounds() ==
              findAll<StepStrip>(rig.pad(1)).front()->getBounds());
    }

    // The large knobs have the same place on all knob pages, and also for the page "Step".
    const auto places = [&] {
        std::vector<juce::Rectangle<int>> all{placeOf(rig.editor, rig.row())};
        for (std::size_t i = 0; i < 4; ++i)
            all.push_back(placeOf(rig.editor, rig.largeKnob(i)));
        return all;
    };
    const auto first = places();
    for (std::size_t i = 1; i < first.size(); ++i)
        CHECK(first[i].getY() == first[0].getBottom() + theme::spaceS);
    CHECK(first[0].getHeight() == 20);
    for (const auto page : kKnobPages) {
        rig.show(page);
        CHECK(places() == first);
    }
    if (numTracks > 1) {
        rig.select(1);
        CHECK(places() == first);
        rig.select(0);
    }
    rig.actions().selectStep(4);
    rig.update();
    CHECK(places() == first);
    CHECK(findButton(rig.sidePanel(), "Reset all")->getHeight() == 20);
    // The name of a button has its width without the place of the marks at both sides.
    for (const auto page : kKnobPages) {
        const float text = juce::GlyphArrangement::getStringWidth(theme::font(theme::typeSmall, true),
                                                                  nameOf(page));
        CHECK(text + 2.0f * 8.0f <= static_cast<float>(rig.button(page).getWidth()));
    }
}

TEST_CASE("The height of the prompt goes to the knobs and then to the step bars") { // F14, U8
    Rig rig;
    auto& pad = rig.pad();
    const auto& knob = rig.padKnob(0);
    const auto& strip = rig.pageStrip();
    const auto& steps = *findAll<StepStrip>(pad).front();
    for (int height = 192; height <= 400; ++height) { // from the smallest to the largest pad
        CAPTURE(height);
        pad.setSize(196, height);
        const bool isRoomy = height >= 230;
        const int knobBefore = juce::jlimit(32, 72, (height - 160) / 3); // before F14
        const int stepsBefore = isRoomy ? juce::jmin(72, height / 6) : 28;
        CHECK(knob.getHeight() >= knobBefore);
        CHECK(knob.getHeight() <= 72);
        if (knob.getHeight() < 72)
            CHECK(steps.getHeight() == stepsBefore);
        else
            CHECK(steps.getHeight() >= stepsBefore);
        const int endOfTitle = findButton(pad, "Solo track 1")->getBottom() + (isRoomy ? 8 + 20 : 3 + 15);
        CHECK(strip.getY() > endOfTitle);
        CHECK(strip.getBottom() + 2 == knob.getY());
        CHECK(rig.padKnob(2).getBottom() < steps.getY());
    }
    CHECK(steps.getHeight() > 100);
    pad.setSize(196, 270); // in the window with the default size
    CHECK(knob.getHeight() == 47);
    pad.setSize(114, 192); // in the smallest window, nothing changed
    CHECK(knob.getHeight() == 32);
    CHECK(steps.getHeight() == 28);
    CHECK(findAll<Fader>(pad).front()->getHeight() == 101);
}

TEST_CASE("The names on the buttons Lock are visible in the smallest window") { // F7, U8
    Rig rig;
    rig.editor.setSize(800, 512);
    const bool isAdaptOn = GENERATE(false, true);
    rig.processor->editSession([&](SessionController& c) { c.setAdapt(rig.id(), isAdaptOn); });
    rig.update();
    auto& panel = *findAll<juce::Viewport>(rig.sidePanel()).front();
    auto* lock = findButton(rig.largeKnob(0), "Lock");
    REQUIRE(lock != nullptr);
    const int hidden = placeOf(panel, *lock).getBottom() - panel.getHeight();
    CHECK(hidden <= (isAdaptOn ? 6 : 0)); // the name does not use the last 6 pixels of the button
}

namespace {

/// How many pixels of the area are different.
int countDifferences(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            count += a.getPixelAt(x, y) != b.getPixelAt(x, y);
    return count;
}

} // namespace

TEST_CASE("The marks have their own place at the right side and do not cross the name") { // F7, U6
    using WindowSize = juce::Point<int>;
    const auto size = GENERATE(WindowSize(800, 512), WindowSize(1180, 756), WindowSize(1600, 1024));
    Rig rig;
    rig.editor.setSize(size.x, size.y);
    rig.update();
    const auto picture = [](juce::Component& part) {
        return part.createComponentSnapshot(part.getLocalBounds(), true, 1.0f);
    };
    auto& strip = rig.pageStrip();
    auto& filter = rig.button(KnobPage::filter);
    const auto plainStrip = picture(strip);
    const auto plainButton = picture(filter);
    const bool hasLock = GENERATE(true, false);
    rig.changePart(0, [&](Part& part) {
        part.knobs[13].locked = hasLock;
        if (!hasLock)
            part.stepSettings = {withValues(4, {13})};
    });
    const auto check = [&](const juce::Image& before, const juce::Image& after, juce::Rectangle<int> area,
                           int width) {
        const auto marks = area.removeFromRight(width);
        CHECK(countDifferences(before, after, area) == 0);
        // The lock is in the lower half, and the diamond is in the upper half.
        const auto top = marks.withHeight(marks.getHeight() / 2 - 1);
        const auto bottom = marks.withTop(marks.getBottom() - marks.getHeight() / 2 + 1);
        CHECK((countDifferences(before, after, top) > 0) == !hasLock);
        CHECK((countDifferences(before, after, bottom) > 0) == hasLock);
    };
    const auto cell = strip.getLocalBounds().removeFromRight(strip.getWidth() / 4);
    // Without a mark, the place is empty: the name does not go there. The corners of the outline are round.
    const auto isEmpty = [](const juce::Image& image, juce::Rectangle<int> area) {
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (!image.getPixelAt(x, y).isTransparent())
                    return false;
        return true;
    };
    CHECK(isEmpty(plainStrip, cell.reduced(2, 4).removeFromRight(kKnobPageMarkWidth)));
    CHECK(isEmpty(plainButton, filter.getLocalBounds().reduced(3, 5).removeFromRight(kKnobPageMarkWidth)));
    check(plainStrip, picture(strip), cell, kKnobPageMarkWidth + 2);
    check(plainButton, picture(filter), filter.getLocalBounds(), kKnobPageMarkWidth + 5);
}

TEST_CASE("The keyboard focus is visible on a knob page in the colour of each track") { // F7, U6
    Rig rig;
    const int slot = GENERATE(range(0, kMaxTracks));
    CAPTURE(slot);
    rig.change([&](Session& session) {
        int next = slot;
        for (Track& track : session.tracks)
            track.slot = next++ % kMaxTracks;
    });
    FakeWindow window(rig.editor);
    window.activate();
    const auto countClearPixels = [&](juce::Component& part) {
        const auto picture = [&] {
            juce::Image image(juce::Image::RGB, part.getWidth(), part.getHeight(), true);
            juce::Graphics g(image);
            g.fillAll(theme::panel);
            part.paintEntireComponent(g, true);
            return image;
        };
        rig.pad(1).grabKeyboardFocus();
        const auto before = picture();
        part.grabKeyboardFocus();
        REQUIRE(part.hasKeyboardFocus(false));
        const auto after = picture();
        int count = 0;
        for (int y = 0; y < part.getHeight(); ++y)
            for (int x = 0; x < part.getWidth(); ++x) {
                const auto a = before.getPixelAt(x, y);
                const auto b = after.getPixelAt(x, y);
                count += std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) +
                             std::abs(a.getBlue() - b.getBlue()) >
                         150;
            }
        return count;
    };
    CHECK(countClearPixels(rig.button(KnobPage::texture)) > 100); // filled
    CHECK(countClearPixels(rig.button(KnobPage::filter)) > 100);  // only an outline
    CHECK(countClearPixels(rig.pageStrip()) > 60);
}

TEST_CASE("The knob page that shows is filled, and the others have only an outline") { // F7, U6
    Rig rig;
    const auto textureShown = pictureOf(rig.pageStrip());
    const auto buttonShown = pictureOf(rig.button(KnobPage::texture));
    rig.show(KnobPage::filter);
    CHECK_FALSE(pictureOf(rig.pageStrip()) == textureShown);
    CHECK_FALSE(pictureOf(rig.button(KnobPage::texture)) == buttonShown);
    const auto image = rig.button(KnobPage::texture)
                           .createComponentSnapshot(rig.button(KnobPage::texture).getLocalBounds());
    CHECK(image.getPixelAt(6, 6).isTransparent()); // the inside
}

TEST_CASE("An old sound and an empty track have a text in place of the buttons") { // F7
    Rig rig;
    const auto texts = [&] {
        juce::StringArray shown;
        for (auto* label : findAll<juce::Label>(rig.row()))
            if (label->isVisible())
                shown.add(label->getText());
        return shown;
    };
    CHECK(texts().isEmpty());
    rig.select(Rig::kOldTrack);
    CHECK(texts() == juce::StringArray{"Sound", "4 knobs"});
    CHECK(rig.row().getTooltip() == "This sound has 4 knobs. A new or an adapted sound has 16.");
    CHECK(findButton(rig.sidePanel(), "Filter") == nullptr);
    CHECK_FALSE(rig.pageStrip(Rig::kOldTrack).isVisible());
    rig.actions().addTrack();
    rig.update();
    CHECK(texts() == juce::StringArray{"Sound"});
    CHECK(rig.row().getTooltip().isEmpty());
    for (std::size_t i = 0; i < 4; ++i)
        CHECK_FALSE(rig.largeKnob(i).isEnabled());
}

// --- the code ---

TEST_CASE("The code of a new sound has the list of its knobs at the end") { // F7, U4
    Rig rig;
    const auto code = rig.sessionView().code;
    const auto list = code.fromFirstOccurrenceOf("; --- knobs ---\n", false, false);
    const auto lines = juce::StringArray::fromLines(list.trimEnd());
    REQUIRE(lines.size() == kKnobCount);
    CHECK(lines[0] == "; kK1 Texture 1 Wave 0.000..1.000 %");
    CHECK(lines[12] == "; kK13 Filter 1 Cutoff 80.000..5000.000 Hz");
    CHECK(code.indexOf("; --- voice ---") < code.indexOf("; --- knobs ---"));
    CHECK_FALSE(code.contains("; knob 1"));

    rig.select(Rig::kOldTrack);
    const auto old = rig.sessionView().code;
    CHECK_FALSE(old.contains("--- knobs ---"));
    CHECK(old.contains("; knob 1 Tone 0.000..1.000 %\n; knob 2 Tone"));
    CHECK(old.indexOf("; knob 4") < old.indexOf("; --- voice ---"));
}

// --- the page "Step" ---

TEST_CASE("A step value on the knob page Filter") { // F7, F6
    Rig rig;
    rig.actions().selectStep(4);
    rig.update();
    rig.show(KnobPage::filter);
    auto& knob = rig.largeKnob(0);
    CHECK(knob.getTitle() == "Cutoff of step 5, Filter");
    rig.log.clear();
    startDrag(knob);
    release(knob);
    rig.update();
    REQUIRE(rig.part().stepSettings.size() == 1);
    const auto values = rig.part().stepSettings[0].values;
    for (std::size_t i = 0; i < values.size(); ++i)
        CHECK(values[i].has_value() == (i == 12));
    CHECK(makeSixteenKnobs()[12].toNormalised(*values[12]) == Approx(knob.position()));
    CHECK(rig.part().knobs == makeSixteenKnobs());
    CHECK(rig.log.gestures.empty());

    // The marks are for this step. A different step has none.
    CHECK(rig.button(KnobPage::filter).getTooltip() ==
          "Shows the filter knobs of this track. Keys 1 to 4. 1 knob has a value for this step.");
    CHECK(rig.describe(rig.button(KnobPage::filter)) ==
          "Knob page Filter, track 1, 1 knob with a value for this step");
    rig.actions().selectStep(5);
    rig.update();
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::filter);
    CHECK_FALSE(rig.button(KnobPage::filter).getTooltip().contains("for this step"));

    // An undo of a value on a hidden knob page does not change the knob page.
    rig.show(KnobPage::shape);
    CHECK(rig.press(kUndo));
    CHECK(rig.part().stepSettings.empty());
    CHECK(rig.actions().knobPage(rig.id()) == KnobPage::shape);
}

TEST_CASE("A new knob page during a drag of a step value ends the drag") { // F7, F6
    Rig rig;
    rig.actions().selectStep(4);
    rig.update();
    auto& knob = rig.largeKnob(0);
    startDrag(knob);
    const Part before = rig.part();
    REQUIRE(before.stepSettings.size() == 1);
    rig.show(KnobPage::filter);
    moveOn(knob);
    release(knob);
    rig.update();
    CHECK(rig.part() == before);
}

TEST_CASE("The page Step shows the knob page that a pad selected while the page was hidden") { // F7, F6
    Rig rig;
    rig.clickStep(4);
    CHECK(rig.largeKnob(0).getTitle() == "Wave of step 5, Texture");
    rig.select(1);
    CHECK(pressKey(rig.pad(0), juce::KeyPress('4'))); // this does not select the track
    CHECK(rig.actions().selected() == rig.id(1));
    rig.select(0);
    rig.clickStep(4);
    CHECK(rig.padKnob(0).getTitle() == "Cutoff, Filter, track 1");
    CHECK(rig.largeKnob(0).getTitle() == "Cutoff of step 5, Filter");
    CHECK(rig.button(KnobPage::filter).getToggleState());
    CHECK_FALSE(rig.button(KnobPage::texture).getToggleState());
    startDrag(rig.largeKnob(0));
    release(rig.largeKnob(0));
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK(rig.part().stepSettings[0].values[12].has_value());
    CHECK_FALSE(rig.part().stepSettings[0].values[0].has_value());
}

TEST_CASE("Reset all removes the values of all knob pages") { // F7, F6
    Rig rig({withValues(4, {0, 5, 12, 13, 15}), withValues(6, {12})});
    rig.actions().selectStep(6);
    rig.update();
    auto* reset = findButton(rig.sidePanel(), "Reset all");
    REQUIRE(reset != nullptr);
    CHECK(reset->getTooltip() == "Removes the 1 value of this step, on all knob pages.");
    rig.actions().selectStep(4);
    rig.update();
    CHECK(reset->getTooltip() == "Removes the 5 values of this step, on all knob pages.");
    CHECK(rig.button(KnobPage::filter).getTooltip().endsWith("3 knobs have a value for this step."));
    click(rig.sidePanel(), "Reset all");
    REQUIRE(rig.part().stepSettings.size() == 1);
    CHECK(rig.part().stepSettings[0].step == 6);
    CHECK_FALSE(reset->isEnabled());

    rig.changePart(0, [](Part& part) {
        part.stepSettings.clear();
        part.knobs = KnobList();
    });
    rig.actions().selectStep(4);
    rig.update();
    CHECK(reset->getTooltip() == "Removes the values of all knobs from this step.");
    CHECK_FALSE(rig.largeKnob(0).getTitle().contains("Texture"));
}

TEST_CASE("The sequencer tells the knob pages of the step values") { // F7, U6
    Rig rig({withValues(4, {12}), withValues(5, {0, 1, 13}), withValues(6, {2, 6, 9})});
    const auto text = [&](int step) { return describeStep(rig.view(), step, false); };
    CHECK(text(4).contains("1 knob value, Filter"));
    CHECK(text(5).contains("3 knob values, Texture and Filter"));
    CHECK(text(6).contains("3 knob values, Texture, Shape and Effects"));
}
