// The editor, without a window (requirements U1 to U8, K3 to K5). The tests send the events of the mouse and
// the keyboard directly to the components.
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>

using Catch::Approx;
using namespace octet;
using namespace octet::test;
using Param = PluginProcessor::Param;
using State = RecordingView::State;

namespace {

constexpr juce::Point<float> kStart{10.0f, 10.0f};

/// Presses the button and moves the mouse up, without a release.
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

/// The tempo control of the header, after the header shows the session.
Fader& tempoControl(juce::Component& editor) {
    runMessages(0.1);
    const auto faders = findAll<Fader>(*findAll<HeaderBar>(editor).front());
    REQUIRE(faders.size() == 1);
    return *faders.front();
}

struct FakeShell final : StandaloneShell {
    juce::PopupMenu createSessionMenu() override { return {}; }
    RecordingView recording() const override { return view; }
    void toggleRecording() override { ++presses; }
    RecordingView view;
    int presses = 0;
};

} // namespace

// --- knobs and faders ---

TEST_CASE("A drag of a knob is one gesture, moves the parameter and locks the knob") { // U7, K4, K5
    OpenEditor host;
    auto& knob = *findAll<KnobControl>(host.editor)[1];
    const double before = knob.position();
    host.log.clear();
    startDrag(knob);
    moveOn(knob);
    release(knob);
    host.update();
    CHECK(knob.position() > before);
    CHECK(host.log.gestures == std::vector<std::string>{"begin 5", "end 5"});
    CHECK(host.parameter(0, Param::knob2).getValue() == Approx(knob.position()).margin(1e-4));
    CHECK(host.session().tracks[0].current()->part.knobs[1].locked);
}

TEST_CASE("Shift makes a drag ten times finer, and a double-click resets the knob") { // U7, K3
    OpenEditor host;
    auto& knob = *findAll<KnobControl>(host.editor).front();
    const auto value = [&] { return static_cast<double>(host.parameter(0, Param::knob1).getValue()); };
    const Knob start = host.session().tracks[0].current()->part.knobs[0];
    const double before = value();
    const auto dragUp = [&](int modifiers) {
        const double from = value();
        knob.mouseDown(mouseAt(knob, kStart, kStart, modifiers));
        knob.mouseDrag(mouseAt(knob, {10.0f, -4.0f}, kStart, modifiers));
        knob.mouseUp(mouseAt(knob, {10.0f, -4.0f}, kStart, modifiers));
        host.update();
        return value() - from;
    };
    const double coarse = dragUp(0);
    CHECK(coarse == Approx(0.1).margin(1e-3)); // 14 of 140 pixels
    CHECK(dragUp(juce::ModifierKeys::shiftModifier) == Approx(coarse / 10.0).margin(1e-3));
    knob.mouseDoubleClick(mouseAt(knob, kStart, kStart));
    host.update();
    CHECK(value() == Approx(before).margin(1e-5));
    CHECK(host.session().tracks[0].current()->part.knobs[0].value == Approx(start.def));
}

TEST_CASE("A key that only locks a knob tells the host that the project changed") { // K4
    OpenEditor host;
    host.parameter(0, Param::knob1).setValue(1.0f);
    host.update();
    REQUIRE_FALSE(host.session().tracks[0].current()->part.knobs[0].locked);
    auto& knob = *findAll<KnobControl>(host.editor).front();
    host.log.clear();
    CHECK(knob.keyPressed(juce::KeyPress(juce::KeyPress::upKey))); // the value is at its end already
    host.update();
    CHECK(host.session().tracks[0].current()->part.knobs[0].locked);
    CHECK(host.log.values.empty());
    CHECK(host.log.projectChanges == 1);

    CHECK(knob.keyPressed(juce::KeyPress(juce::KeyPress::downKey))); // only a parameter changes
    host.update();
    CHECK(host.log.values == std::vector<int>{4});
    CHECK(host.log.projectChanges == 1);
}

TEST_CASE("A key during a drag does not start a second gesture") {
    OpenEditor host;
    auto& knob = *findAll<KnobControl>(host.editor)[0];
    host.log.clear();
    startDrag(knob);
    CHECK(knob.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(knob.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    release(knob);
    CHECK(host.log.gestures == std::vector<std::string>{"begin 4", "end 4"});
}

TEST_CASE("A gesture ends on its own parameter if the session changes during a drag") {
    const bool isVolume = GENERATE(false, true); // before the sections, or Catch2 does not run all four cases
    OpenEditor host;
    auto other = host.session();
    juce::Component* area = &padOf(host.editor, other.tracks[0].id);
    SECTION("in a pad, when two tracks exchange their outputs") {
        std::swap(other.tracks[0].slot, other.tracks[1].slot);
    }
    SECTION("in the side panel, when the selected track is gone") {
        area = &host.sidePanel();
        other.tracks.erase(other.tracks.begin());
    }
    auto& knob = *findAll<KnobControl>(*area).front();
    auto& control = isVolume ? static_cast<ValueControl&>(*findAll<Fader>(*area).front()) : knob;
    const auto kind = isVolume ? Param::volume : Param::knob1;
    const auto index = std::to_string(static_cast<int>(kind));
    host.log.clear();
    startDrag(control);
    host.setState(saveSession(other));
    const auto expected = host.session();
    host.update(); // the editor shows the new session, while the user still holds the button
    moveOn(control);
    release(control);
    host.update();

    CHECK(host.log.gestures == std::vector<std::string>{"begin " + index, "end " + index});
    CHECK(host.session() == expected); // the rest of the drag does not move a control of the new track
    auto& parameter = host.parameter(0, kind);
    parameter.setValue(0.123f);
    CHECK(parameter.getValue() == 0.123f); // the parameter follows the host again
}

TEST_CASE("A gesture remembers its parameter, also if the view gets a different track first") {
    Host host;
    juce::Component owner;
    TrackActions actions(*host.processor, owner);
    TrackView view;
    view.slot = 2;
    Fader fader(Fader::Style::vertical);
    actions.connectGesture(fader, view, Param::pan);
    startDrag(fader);
    view.slot = 5;
    release(fader);
    CHECK(host.log.gestures == std::vector<std::string>{"begin 17", "end 17"});
}

TEST_CASE("A value field with text for one track does not change a different track") {
    OpenEditor host;
    auto other = host.session();
    other.tracks.erase(other.tracks.begin());
    auto& volume = *findAll<Fader>(host.sidePanel()).front();
    volume.showValueEditor();
    REQUIRE(findAll<juce::TextEditor>(volume).size() == 1);
    findAll<juce::TextEditor>(volume).front()->setText("11", juce::dontSendNotification);
    host.setState(saveSession(other));
    host.update();
    CHECK(findAll<juce::TextEditor>(volume).empty());
    CHECK(host.session().tracks[0].volume == other.tracks[0].volume);
}

TEST_CASE("A drag and a value field end when a session with the same tracks opens") { // H6, U7
    const bool isPad = GENERATE(true, false);
    const bool isVolume = GENERATE(true, false);
    const bool isUpdated = GENERATE(true, false); // false: the event comes before the update of the view
    CAPTURE(isPad, isVolume, isUpdated);
    OpenEditor host;
    auto other = host.session(); // the ids, the outputs and the versions are the same
    other.tracks[0].versions[0].part.title = "Other";
    juce::Component& area =
        isPad ? static_cast<juce::Component&>(padOf(host.editor, other.tracks[0].id)) : host.sidePanel();
    auto& knob = *findAll<KnobControl>(area).front();
    auto& control = isVolume ? static_cast<ValueControl&>(*findAll<Fader>(area).front()) : knob;
    const auto openOther = [&] {
        host.setState(saveSession(other));
        if (isUpdated)
            host.update();
    };
    SECTION("a drag") {
        startDrag(control);
        openOther();
        const auto expected = host.session();
        moveOn(control);
        release(control);
        host.update();
        CHECK(host.session() == expected);
    }
    SECTION("a value field") {
        control.showValueEditor();
        auto& field = *findAll<juce::TextEditor>(control).front();
        field.setText("11", juce::dontSendNotification);
        openOther();
        const auto expected = host.session();
        CHECK(findAll<juce::TextEditor>(control).empty() == isUpdated);
        if (!isUpdated)
            field.onReturnKey();
        host.update();
        CHECK(host.session() == expected);
    }
    // The control shows the value of the new session, and it works again.
    startDrag(control);
    release(control);
    host.update();
    const Track track = host.session().tracks[0];
    CHECK_FALSE((isVolume ? track.volume == other.tracks[0].volume
                          : track.current()->part.knobs[0] == other.tracks[0].current()->part.knobs[0]));
}

TEST_CASE("The wheel scrolls the side panel and does not move its controls") {
    OpenEditor host;
    host.editor.setSize(800, 512);
    host.update();
    const auto before = host.session();
    auto& view = *findAll<juce::Viewport>(host.sidePanel()).front();
    REQUIRE(view.getViewedComponent()->getHeight() > view.getViewHeight());
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = -0.05f;
    wheel.isSmooth = true;
    const int y = GENERATE(60, 140, 220);
    for (int i = 0; i < 60; ++i) {
        auto* target = view.getComponentAt(juce::Point<int>(60, y));
        REQUIRE(target != nullptr);
        target->mouseWheelMove(mouseAt(*target, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
    }
    CHECK(view.getViewPositionY() == view.getViewedComponent()->getHeight() - view.getViewHeight());
    for (auto* control : findAll<ValueControl>(host.sidePanel()))
        control->mouseWheelMove(mouseAt(*control, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
    CHECK(host.session() == before);
}

TEST_CASE("The wheel moves a control only while the user touches the trackpad") {
    Fader fader(Fader::Style::vertical);
    int changes = 0;
    fader.onChange = [&](double) { ++changes; };
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.2f;
    wheel.isInertial = true;
    fader.mouseWheelMove(mouseAt(fader, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
    CHECK(changes == 0);
    wheel.isInertial = false;
    fader.mouseWheelMove(mouseAt(fader, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
    CHECK(changes == 1);
}

TEST_CASE("One movement of the wheel is one gesture for the host") { // K5, U7
    OpenEditor host;
    auto& knob = *findAll<KnobControl>(host.sidePanel()).front();
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.1f;
    FakeWindow window(host.editor);
    window.activate();
    knob.grabKeyboardFocus();
    host.log.clear();
    const auto scroll = [&] {
        for (int i = 0; i < 3; ++i)
            knob.mouseWheelMove(mouseAt(knob, {5.0f, 5.0f}, {5.0f, 5.0f}), wheel);
    };
    scroll();
    CHECK(host.log.gestures == std::vector<std::string>{"begin 4"});
    SECTION("until a pause") {
        runMessages(0.7);
    }
    SECTION("until the focus goes to a different control") {
        findAll<KnobControl>(host.sidePanel())[1]->grabKeyboardFocus();
    }
    CHECK(host.log.gestures == std::vector<std::string>{"begin 4", "end 4"});
    knob.grabKeyboardFocus();
    scroll();
    knob.keyPressed(juce::KeyPress(juce::KeyPress::downKey)); // a gesture of its own
    CHECK(host.log.gestures ==
          std::vector<std::string>{"begin 4", "end 4", "begin 4", "end 4", "begin 4", "end 4"});
}

TEST_CASE("A control shows the newest value of the view after a movement") { // U7
    Fader fader(Fader::Style::vertical);
    fader.setPosition(0.5);
    startDrag(fader);
    const double dragged = fader.position();
    REQUIRE(dragged != 0.5);
    fader.setPosition(0.3);
    CHECK(fader.position() == dragged); // the control leads
    release(fader);
    CHECK(fader.position() == 0.3);
    startDrag(fader);
    fader.setPosition(0.2);
    moveOn(fader);
    const double moved = fader.position();
    release(fader); // the last value of the view is older than the last change
    CHECK(fader.position() == moved);
}

TEST_CASE("A value field that the user does not edit changes nothing") { // K4
    OpenEditor host;
    auto& knob = *findAll<KnobControl>(host.editor).front();
    auto& parameter = host.parameter(0, Param::knob1);
    knob.showValueEditor();
    parameter.setValue(0.9f); // automation, while the field is open
    host.update();
    auto& field = *findAll<juce::TextEditor>(knob).front();
    SECTION("without text from the user") {
        field.onFocusLost();
        host.update();
        CHECK(parameter.getValue() == 0.9f);
        CHECK_FALSE(host.session().tracks[0].current()->part.knobs[0].locked);
    }
    SECTION("with text from the user") {
        const Knob shown = host.session().tracks[0].current()->part.knobs[0];
        field.setText(juce::String(shown.min), juce::dontSendNotification);
        field.onReturnKey();
        host.update();
        CHECK(parameter.getValue() == Approx(0.0f).margin(1e-5));
        CHECK(host.session().tracks[0].current()->part.knobs[0].locked);
    }
}

// --- keyboard ---

TEST_CASE("Delete and Command+D act on a track only if its pad has the focus") { // T1, U6
    OpenEditor host;
    const auto id = host.session().tracks[0].id;
    const auto key =
        GENERATE(juce::KeyPress(juce::KeyPress::deleteKey), juce::KeyPress(juce::KeyPress::backspaceKey),
                 juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0));
    auto& pad = padOf(host.editor, id);
    for (auto* strip : findAll<CellStrip>(pad))
        pressKey(*strip, key);
    for (auto* button : findAll<juce::TextButton>(pad))
        pressKey(*button, key);
    host.update();
    CHECK(host.session().tracks.size() == 4);

    CHECK_FALSE(pad.handleKey(key, false));
    CHECK(pad.handleKey(key, true));
    host.update();
    CHECK(host.session().tracks.size() == (key.getModifiers().isCommandDown() ? 5 : 3));
}

TEST_CASE("After a removal, the pad of the selected track has the focus") { // T1, U6
    OpenEditor host;
    FakeWindow window(host.editor);
    window.activate();
    const auto tracks = host.session().tracks;
    auto& actions = dynamic_cast<PluginEditor&>(host.editor).actions();
    const auto focused = [&]() -> std::uint64_t {
        const auto* pad = dynamic_cast<TrackPad*>(juce::Component::getCurrentlyFocusedComponent());
        return pad != nullptr ? pad->trackId() : 0;
    };
    actions.select(tracks[2].id);
    host.update();
    padOf(host.editor, tracks[2].id).grabKeyboardFocus();
    SECTION("Delete two times") {
        window.press(juce::KeyPress::deleteKey);
        CHECK(focused() == tracks[1].id);
        window.press(juce::KeyPress::deleteKey);
        CHECK(focused() == tracks[0].id);
        REQUIRE(host.session().tracks.size() == 2);
        CHECK(host.session().tracks[0].id == tracks[0].id);
        CHECK(host.session().tracks[1].id == tracks[3].id);
    }
    SECTION("the copy is selected") {
        window.press('d', juce::ModifierKeys::commandModifier);
        const auto copy = actions.selected();
        REQUIRE(copy != tracks[2].id);
        REQUIRE(focused() == tracks[2].id);
        window.press(juce::KeyPress::deleteKey);
        CHECK(host.session().find(tracks[2].id) == nullptr);
        CHECK(focused() == copy);
    }
    SECTION("the last track goes away") {
        for (int i = 0; i < 4; ++i)
            window.press(juce::KeyPress::deleteKey);
        CHECK(host.session().tracks.empty());
        CHECK(findButton(host.editor, "Add track")->hasKeyboardFocus(false));
    }
}

TEST_CASE("Add track gives the focus away when the session is full") { // T1, U6
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    auto& editor = host.openEditor();
    FakeWindow window(editor);
    window.activate();
    findButton(editor, "Add track")->grabKeyboardFocus();
    for (int i = 4; i < kMaxTracks; ++i)
        window.press(juce::KeyPress::returnKey);
    REQUIRE(host.session().tracks.size() == static_cast<std::size_t>(kMaxTracks));
    CHECK_FALSE(findButton(editor, "16 of 16 tracks")->isEnabled());
    CHECK(padOf(editor, host.session().tracks.back().id).hasKeyboardFocus(false));
    window.press(juce::KeyPress::spaceKey);
    CHECK(host.processor->transport().isPlaying());
}

TEST_CASE("The scrolled areas are not stops of the Tab key") { // U6: they have no name and show no focus
    OpenEditor host;
    const auto areas = findAll<juce::Viewport>(host.editor);
    CHECK(areas.size() >= 2);
    for (const auto* area : areas)
        CHECK_FALSE(area->getWantsKeyboardFocus());
}

TEST_CASE("Without a track, the large button does not ask for a model that is connected") { // G1
    const bool isConnected = GENERATE(true, false);
    FakeConnection fake(isConnected);
    OpenEditor host(fake.connection);
    if (isConnected)
        REQUIRE(runUntil([&] { return hasModel(fake.connection->view()); }));
    host.processor->editSession([](SessionController& c) {
        while (!c.session().tracks.empty())
            c.removeTrack(c.session().tracks[0].id);
    });
    host.update();
    const auto* button = findButton(host.sidePanel(), isConnected ? "Generate" : "Connect a model");
    REQUIRE(button != nullptr);
    CHECK_FALSE(button->isEnabled());
}

TEST_CASE("An arrow key on a list of words opens the list and does not change the prompt") { // U4, U6
    OpenEditor host;
    const auto id = host.session().tracks[0].id;
    const auto code = GENERATE(juce::KeyPress::downKey, juce::KeyPress::upKey, juce::KeyPress::leftKey,
                               juce::KeyPress::rightKey);
    const auto before = host.session().find(id)->prompt;
    int lists = 0;
    for (auto* list : findAll<juce::ComboBox>(host.sidePanel())) {
        if (!list->getTitle().startsWith("Add a word"))
            continue;
        ++lists;
        CHECK(pressKey(*list, juce::KeyPress(code)));
        CHECK(list->isPopupActive());
        list->hidePopup();
        list->setEnabled(false); // no menu of the system opens in the test
    }
    CHECK(lists == 3);
    host.update();
    CHECK(host.session().find(id)->prompt == before);
}

TEST_CASE("The keyboard selects, moves and restores tracks") { // T1, T2, U6
    OpenEditor host;
    const auto id = host.session().tracks[1].id;
    auto& pad = padOf(host.editor, id);
    CHECK(pad.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    host.update();
    CHECK(pad.getTitle().endsWith("selected"));
    CHECK(pad.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier, 0)));
    CHECK(host.session().tracks[2].id == id);
    CHECK(pad.handleKey(juce::KeyPress(juce::KeyPress::deleteKey), true));
    host.update();
    CHECK(host.session().tracks.size() == 3);
    CHECK(host.editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    CHECK(host.session().tracks.size() == 4);
    CHECK(host.session().tracks[2].id == id);
}

TEST_CASE("Command+Z after an edit and a removal, in both orders") { // F6, T2
    OpenEditor host;
    const auto before = host.session();
    const auto id = before.tracks[1].id;
    auto& strip = *findAll<StepStrip>(padOf(host.editor, before.tracks[0].id)).front();
    const auto edit = [&] {
        const juce::Point<float> first(1.0f, 5.0f);
        strip.mouseUp(mouseAt(strip, first, first));
        host.update();
        REQUIRE(host.session().tracks[0].current()->part.mutedSteps == std::vector<int>{0});
    };
    const auto remove = [&] {
        CHECK(padOf(host.editor, id).handleKey(juce::KeyPress(juce::KeyPress::deleteKey), true));
        host.update();
        REQUIRE(host.session().tracks.size() == 3);
    };
    const auto press = [&](int modifiers) {
        const bool isUsed = host.editor.keyPressed(juce::KeyPress('z', modifiers, 0));
        host.update();
        return isUsed;
    };
    constexpr int kUndo = juce::ModifierKeys::commandModifier;
    constexpr int kRedo = juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier;
    const auto isEdited = [&] { return !host.session().tracks[0].current()->part.mutedSteps.empty(); };
    const auto isRemoved = [&] { return host.session().tracks.size() == 3; };
    const bool editIsFirst = GENERATE(true, false);
    if (editIsFirst) {
        edit();
        remove();
    } else {
        remove();
        edit();
    }
    CHECK(press(kUndo));
    CHECK(isEdited() == editIsFirst);
    CHECK(isRemoved() == !editIsFirst);
    CHECK(press(kUndo));
    CHECK(host.session() == before);
    CHECK_FALSE(press(kUndo)); // the host can use the key
    CHECK(press(kRedo));
    CHECK(isEdited() == editIsFirst);
    CHECK(isRemoved() == !editIsFirst);
    CHECK(press(kRedo));
    CHECK(isEdited());
    CHECK(isRemoved());
    CHECK_FALSE(press(kRedo));
}

TEST_CASE("The space key starts and stops the transport of the standalone app") { // A1
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    auto& editor = host.openEditor();
    const juce::KeyPress space(juce::KeyPress::spaceKey);
    CHECK(editor.keyPressed(space));
    CHECK(host.processor->transport().isPlaying());
    CHECK(editor.keyPressed(space));
    CHECK_FALSE(host.processor->transport().isPlaying());
}

// --- other parts ---

TEST_CASE("A click on a step switches the step off") { // T8
    OpenEditor host;
    auto& strip = *findAll<StepStrip>(host.editor).front();
    REQUIRE(host.session().tracks[0].current()->part.mutedSteps.empty());
    const juce::Point<float> first(1.0f, 5.0f);
    strip.mouseUp(mouseAt(strip, first, first));
    CHECK(host.session().tracks[0].current()->part.mutedSteps == std::vector<int>{0});
}

TEST_CASE("Each pad shows its own pages and its own position") { // T6, U2
    OpenEditor host;
    REQUIRE(host.session().tracks.size() >= 3);
    const std::array lengths{std::pair{32, 2}, std::pair{20, 2}, std::pair{12, 1}}; // steps and pages
    auto session = host.session();
    for (std::size_t i = 0; i < lengths.size(); ++i) {
        auto& part = session.tracks[i].versions[0].part;
        part.steps = lengths[i].first;
        part.bars = lengths[i].second;
    }
    host.setState(saveSession(session));
    host.waitUntilIdle();
    const auto pageOf = [&](std::size_t track) { // the text for a screen reader
        auto& pages = *findAll<BarStrip>(padOf(host.editor, session.tracks[track].id)).front();
        return pages.createAccessibilityHandler()->getTitle().fromFirstOccurrenceOf("page ", false, false);
    };
    const auto pictureOf = [&](std::size_t track, double beat) {
        auto& pad = padOf(host.editor, session.tracks[track].id);
        pad.setPlayBeat(beat);
        auto& steps = *findAll<StepStrip>(pad).front();
        const juce::Image image = steps.createComponentSnapshot(steps.getLocalBounds());
        juce::MemoryOutputStream png;
        juce::PNGImageFormat().writeImageToStream(image, png);
        return png.getMemoryBlock();
    };

    CHECK(pageOf(0) == "1 of 2, shown");
    CHECK(pageOf(1) == "1 of 2, shown");
    CHECK(pageOf(2) == "1 of 1, shown");
    host.usePlayHead();
    host.prepare();
    host.head.position.setPpqPosition(5.5); // step 22 of the song
    host.playOneBlock();
    host.update();
    CHECK(pageOf(0) == "1 of 2");               // step 22 is on page 2
    CHECK(pageOf(1) == "1 of 2, shown, plays"); // step 2
    CHECK(pageOf(2) == "1 of 1, shown, plays"); // step 10

    CHECK(pictureOf(2, 0.0) == pictureOf(2, 3.0)); // the track has 12 steps
    CHECK(pictureOf(2, 0.0) == pictureOf(2, 60.2));
    CHECK_FALSE(pictureOf(2, 0.0) == pictureOf(2, 0.25));
    CHECK_FALSE(pictureOf(2, 0.0) == pictureOf(2, -1.0));
}

TEST_CASE("A click on the second page of a pad switches a step of this page") { // T8
    OpenEditor host;
    auto session = host.session();
    auto& part = session.tracks[0].versions[0].part;
    part.notes = {{4.0, 0.25, 60, 0.8}};
    host.setState(saveSession(session));
    host.waitUntilIdle();
    auto& pad = padOf(host.editor, session.tracks[0].id);
    auto& pages = *findAll<BarStrip>(pad).front();
    const juce::Point<float> second(static_cast<float>(pages.getWidth()) * 0.3f, 2.0f); // of four
    pages.mouseUp(mouseAt(pages, second, second));
    auto& steps = *findAll<StepStrip>(pad).front();
    const juce::Point<float> first(1.0f, 5.0f);
    steps.mouseUp(mouseAt(steps, first, first));
    CHECK(host.session().tracks[0].current()->part.mutedSteps == std::vector<int>{16});
}

TEST_CASE("The code shows the length of the track and the notes that it plays") { // T6
    OpenEditor host;
    auto session = host.session();
    auto& part = session.tracks[0].versions[0].part;
    part.notes = {{0.0, 0.25, 60, 0.8}, {2.0, 0.25, 60, 0.8}, {3.5, 0.25, 60, 0.8}};
    const auto firstLine = [&](int steps) {
        part.steps = steps;
        host.setState(saveSession(session));
        juce::String code;
        host.processor->gate().tryRead(
            [&](const SessionController& c) { code = makeSessionView(c, session.tracks[0].id, {}).code; });
        return code.upToFirstOccurrenceOf("\n", false, false);
    };
    CHECK(firstLine(12).endsWith(", 12 steps, 2 notes"));
    CHECK(firstLine(64).endsWith(", 4 bars, 3 notes"));
}

TEST_CASE("The list of the bars has 8 only for an old session") { // T6
    OpenEditor host;
    const auto lists = findAll<juce::ComboBox>(host.header());
    const auto found = std::find_if(lists.begin(), lists.end(), [](const auto* list) {
        return list->getTitle().startsWith("Number of bars");
    });
    REQUIRE(found != lists.end());
    auto& bars = **found;
    const auto choices = [&] {
        juce::StringArray texts;
        for (int i = 0; i < bars.getNumItems(); ++i)
            texts.add(bars.getItemText(i));
        return texts.joinIntoString(" ");
    };
    CHECK(choices() == "1 2 3 4");
    CHECK(bars.getText() == "4");

    auto session = host.session();
    session.bars = kLegacyBars;
    host.setState(saveSession(session));
    host.update();
    CHECK(choices() == "1 2 3 4 8");
    CHECK(bars.getText() == "8");
    CHECK(host.session().bars == 8);

    bars.setSelectedId(3, juce::sendNotificationSync);
    host.update();
    CHECK(host.session().bars == 3);
    CHECK(choices() == "1 2 3 4");
    CHECK(bars.getText() == "3");
}

TEST_CASE("An update of the header does not take back a choice in a list") { // T4, T6
    OpenEditor host;
    const auto listOf = [&](const juce::String& title) -> juce::ComboBox& {
        const auto lists = findAll<juce::ComboBox>(host.header());
        const auto found = std::find_if(lists.begin(), lists.end(), [&](const auto* list) {
            return list->getTitle().startsWith(title);
        });
        REQUIRE(found != lists.end());
        return **found;
    };
    auto& root = listOf("Root");
    auto& type = listOf("Type");
    auto& bars = listOf("Number of bars");
    const auto showSession = [&] { // before the messages of the lists
        SessionView view;
        host.processor->gate().edit([&](const SessionController& c) {
            view = makeSessionView(c, c.session().tracks[0].id, host.processor->connection().view());
        });
        host.header().setView(view);
    };
    const auto before = host.session();
    REQUIRE(before.scale != Scale{4, ScaleType::dorian});
    root.setSelectedId(5); // as the menu does it: JUCE sends the choice later
    type.setSelectedId(static_cast<int>(ScaleType::dorian) + 1);
    bars.setSelectedId(2);
    const auto choices = [&] {
        return std::array{root.getSelectedId(), type.getSelectedId(), bars.getSelectedId()};
    };
    const auto chosen = choices();
    SECTION("an update of the same session") {
        host.processor->editSession([](SessionController& c) { c.setTempo(99.0); });
        showSession();
        CHECK(choices() == chosen);
        host.update();
        CHECK(host.session().scale == Scale{4, ScaleType::dorian});
        CHECK(host.session().bars == 2);
        CHECK(choices() == chosen);
        host.processor->editSession([](SessionController& c) { c.setBars(3); }); // the lists follow again
        host.update();
        CHECK(bars.getSelectedId() == 3);
    }
    SECTION("a choice that comes before the update") {
        host.update();
        host.setState(saveSession(before));
        root.setSelectedId(8, juce::sendNotificationSync);
        bars.setSelectedId(1, juce::sendNotificationSync);
        CHECK(host.session() == before);
        host.update();
        CHECK(root.getSelectedId() == before.scale.root + 1);
        CHECK(bars.getSelectedId() == before.bars);
    }
    SECTION("a different session") {
        host.setState(saveSession(before));
        const bool isUpdated = GENERATE(true, false);
        CAPTURE(isUpdated);
        if (isUpdated)
            showSession();
        host.update();
        CHECK(host.session() == before);
        CHECK(choices() == std::array{before.scale.root + 1, static_cast<int>(before.scale.type) + 1,
                                      before.bars});
    }
}

TEST_CASE("The question about the backend does not change a session that opens in the meantime") { // S3, H6
    OpenEditor host;
    std::function<void(int)> answer;
    host.header().onQuestion = [&](const juce::MessageBoxOptions& options, auto onAnswer) {
        CHECK(options.getTitle() == "Change the backend to Other?");
        answer = std::move(onAnswer);
    };
    const auto before = host.session();
    host.header().askToChangeBackend("other", "Other");
    REQUIRE(answer);
    CHECK(host.session() == before);
    SECTION("the same session") {
        const int button = GENERATE(0, 1); // Cancel and Change
        host.log.projectChanges = 0;
        answer(button);
        runMessages(0.05);
        CHECK(host.session().backendId == (button == 1 ? "other" : before.backendId));
        CHECK(host.log.projectChanges == button);
    }
    SECTION("a different session") {
        auto other = before; // the ids are the same
        other.tracks[0].prompt = "Other";
        host.setState(saveSession(other));
        const bool isUpdated = GENERATE(true, false);
        CAPTURE(isUpdated);
        if (isUpdated)
            host.update();
        host.log.projectChanges = 0;
        answer(1);
        runMessages(0.05);
        CHECK(host.session() == other);
        CHECK(host.log.projectChanges == 0);
    }
}

TEST_CASE("The tempo control does not change a session that opens in the meantime") { // T3, H6
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    auto& tempo = tempoControl(host.openEditor());
    auto other = host.session();
    other.tempo = 90.0;
    const bool isUpdated = GENERATE(true, false); // false: the event comes before the update of the view
    CAPTURE(isUpdated);
    const auto openOther = [&] {
        host.setState(saveSession(other));
        if (isUpdated)
            runMessages(0.1);
    };
    SECTION("a drag") {
        startDrag(tempo);
        openOther();
        moveOn(tempo);
        release(tempo);
    }
    SECTION("a value field") {
        tempo.showValueEditor();
        auto& field = *findAll<juce::TextEditor>(tempo).front();
        field.setText("150", juce::dontSendNotification);
        openOther();
        CHECK(findAll<juce::TextEditor>(tempo).empty() == isUpdated);
        if (!isUpdated)
            field.onReturnKey();
    }
    SECTION("a double-click") {
        openOther();
        if (!isUpdated)
            tempo.mouseDoubleClick(mouseAt(tempo, {5.0f, 5.0f}, {5.0f, 5.0f}));
    }
    CHECK(host.tempo() == 90.0);
    runMessages(0.1);
    CHECK(tempo.valueText() == "90 BPM");
    startDrag(tempo); // the control works again
    release(tempo);
    CHECK(host.tempo() > 90.0);
}

TEST_CASE("The header shows the tempo of the host") { // T3
    OpenEditor host;
    const auto shows = [&](const juce::String& text) {
        const auto labels = findAll<juce::Label>(*findAll<HeaderBar>(host.editor).front());
        return std::any_of(labels.begin(), labels.end(),
                           [&](const auto* label) { return label->isVisible() && label->getText() == text; });
    };
    CHECK(shows("No host tempo"));
    host.usePlayHead();
    host.prepare();
    host.playOneBlock();
    host.update();
    CHECK(shows("Host 124 BPM"));
    host.head.position.setBpm(97.5);
    host.playOneBlock();
    host.update();
    CHECK(shows("Host 97.5 BPM"));
}

TEST_CASE("The record button shows the state, and Return presses it") { // A4, U6
    FakeShell shell;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.processor->setShell(&shell);
    auto& editor = host.openEditor();
    runMessages(0.1);
    REQUIRE(findAll<RecordButton>(editor).size() == 1);
    auto& button = *findAll<RecordButton>(editor).front();
    const auto shows = [&](RecordingView view, const juce::String& text, const juce::String& title) {
        shell.view = view;
        runMessages(0.1);
        CAPTURE(text);
        CHECK(isVisibleIn(editor, button));
        CHECK(button.getButtonText() == text);
        CHECK(button.getTitle() == title);
        CHECK(button.getTooltip() == title);
    };
    shows({}, "Record", "Record full bars to a WAV file");
    CHECK(button.getWantsKeyboardFocus());
    CHECK(pressKey(button, juce::KeyPress(juce::KeyPress::returnKey)));
    runMessages(0.1);
    CHECK(shell.presses == 1);
    shows({State::waiting}, "Waits", "The recording starts at the next bar. Press to cancel.");
    shows({State::recording, 4}, "Bar 4", "GrooveLM records. Press to end at the next bar.");
    shows({State::recording, 5}, "Bar 5", "GrooveLM records. Press to end at the next bar.");
    shows({State::ending}, "Ends", "The recording ends at the next bar.");
    shows({State::saving}, "Saves", "GrooveLM completes the file.");
    host.closeEditor();
    host.processor->setShell(nullptr);
}

TEST_CASE("The tempo is locked during a recording") { // A4, T3
    FakeShell shell;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.processor->setShell(&shell);
    constexpr double before = 97.0; // a double-click changes it to 120
    host.processor->editSession([](SessionController& c) { c.setTempo(before); });
    auto& tempo = tempoControl(host.openEditor());
    const double position = tempo.position();
    const auto type = [&](const juce::String& text) {
        findAll<juce::TextEditor>(tempo).front()->setText(text, juce::dontSendNotification);
        findAll<juce::TextEditor>(tempo).front()->onReturnKey();
    };

    tempo.showValueEditor(); // it is open when the recording starts
    shell.view = {State::waiting};
    CHECK(tempo.isEnabled()); // before the next timer call of the header
    type("90");
    CHECK(host.tempo() == before);
    CHECK(tempo.position() == position); // the control shows the correct tempo
    tempo.mouseDoubleClick(mouseAt(tempo, {5.0f, 5.0f}, {5.0f, 5.0f}));
    CHECK(host.tempo() == before);
    runMessages(0.1);
    CHECK_FALSE(tempo.isEnabled());
    CHECK(tempo.getTooltip() == "The tempo is locked during a recording.");
    CHECK_FALSE(tempo.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(host.tempo() == before);

    shell.view = {};
    runMessages(0.1);
    CHECK(tempo.isEnabled());
    CHECK(tempo.getTooltip().startsWith("Tempo. "));
    tempo.showValueEditor();
    type("90");
    CHECK(host.tempo() == 90.0);
    host.closeEditor();
    host.processor->setShell(nullptr);
}

TEST_CASE("A recording starts while the user drags the tempo") { // A4, U7
    FakeShell shell;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.processor->setShell(&shell);
    auto& tempo = tempoControl(host.openEditor());
    startDrag(tempo);
    runMessages(0.1);
    const double before = host.tempo();
    const double position = tempo.position();
    REQUIRE(before > 120.0);

    shell.view = {State::waiting};
    moveOn(tempo);
    CHECK(host.tempo() == before);
    runMessages(0.1);
    CHECK(tempo.position() == Approx(position).margin(0.001)); // the session rounds to 0.1 BPM
    release(tempo);
    CHECK(host.tempo() == before);
    CHECK(tempo.position() == Approx(position).margin(0.001));
    host.closeEditor();
    host.processor->setShell(nullptr);
}

TEST_CASE("The keyboard works after a recording locks the tempo") { // A4, U6
    FakeShell shell;
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    host.processor->setShell(&shell);
    auto& editor = host.openEditor();
    {
        FakeWindow window(editor);
        auto& tempo = tempoControl(editor);
        tempo.grabKeyboardFocus();
        REQUIRE(tempo.hasKeyboardFocus(false));
        const double before = host.tempo();
        SECTION("the control has the focus") {}
        SECTION("the user types a value") {
            window.press(juce::KeyPress::returnKey);
            REQUIRE(findAll<juce::TextEditor>(tempo).size() == 1);
            findAll<juce::TextEditor>(tempo).front()->setText("90", juce::dontSendNotification);
        }
        shell.view = {State::waiting};
        runMessages(0.1);
        CHECK(host.tempo() == before);
        CHECK(findAll<juce::TextEditor>(tempo).empty());
        CHECK(findAll<RecordButton>(editor).front()->hasKeyboardFocus(false));
        window.press(juce::KeyPress::spaceKey);
        CHECK(host.processor->transport().isPlaying());
        window.press(juce::KeyPress::tabKey);
        CHECK(editor.hasKeyboardFocus(true));
        CHECK_FALSE(findAll<RecordButton>(editor).front()->hasKeyboardFocus(false));

        shell.view = {State::recording, 1}; // a new state does not move the focus
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        runMessages(0.1);
        CHECK(juce::Component::getCurrentlyFocusedComponent() == focused);
    }
    host.closeEditor();
    host.processor->setShell(nullptr);
}

TEST_CASE("The notice shows a long message completely") { // A4: the message has the folder of the file
    OpenEditor host;
    host.editor.setSize(800, 512);
    const auto show = [&](const juce::String& text) -> TextBlock& {
        host.processor->setNotice(text);
        host.update();
        for (auto* block : findAll<TextBlock>(host.editor))
            if (block->text() == text && isVisibleIn(host.editor, *block))
                return *block;
        FAIL("The notice is not visible.");
        std::abort();
    };
    const int oneLine = show("Short").getHeight();
    auto& notice = show(juce::String::repeatedString("A long message. ", 20));
    CHECK(notice.getHeight() > oneLine);
    CHECK(notice.getHeight() == notice.heightFor(notice.getWidth()));
    CHECK(notice.getParentComponent()->getLocalBounds().contains(notice.getBounds()));
    host.processor->setNotice({});
    host.update();
    CHECK_FALSE(isVisibleIn(host.editor, notice));
}

TEST_CASE("Without the standalone app there is no record button") { // A4
    OpenEditor host;
    for (auto* button : findAll<RecordButton>(host.editor))
        CHECK_FALSE(button->isVisible());
    CHECK(findButton(host.editor, "Record") == nullptr);
}

TEST_CASE("A picker adds its word to the prompt") { // G1
    OpenEditor host;
    auto& prompt = *findAll<PromptSection>(host.editor).front();
    auto& mood = *findAll<juce::ComboBox>(prompt).back();
    const auto word = mood.getItemText(4);
    mood.setSelectedId(5, juce::sendNotificationSync);
    host.update();
    CHECK(juce::String(host.session().tracks[0].prompt).endsWith(", " + word));
    CHECK(mood.getSelectedId() == 0);
}

TEST_CASE("The prompt field does not lose text that the session does not have yet") {
    PromptSection prompt;
    juce::StringArray sent;
    prompt.onPromptChange = [&](const juce::String& text) { sent.add(text); };
    auto& field = *findAll<juce::TextEditor>(prompt).back();
    prompt.setPrompt(1, 1, "a");
    field.setText("ab");
    prompt.setPrompt(1, 1, "a"); // an update of the session before the message about the new text
    CHECK(field.getText() == "ab");
    runMessages(0.05);
    CHECK(sent == juce::StringArray("ab"));
    prompt.setPrompt(1, 1, "z");
    CHECK(field.getText() == "z");
    prompt.setPrompt(1, 2, "q");
    CHECK(field.getText() == "q");
}

TEST_CASE("The prompt does not go to a session that opens in the meantime") { // H6
    OpenEditor host;
    auto& field = *findAll<juce::TextEditor>(*findAll<PromptSection>(host.editor).front()).back();
    auto other = host.session(); // the ids are the same
    const bool hasSamePrompt = GENERATE(true, false);
    CAPTURE(hasSamePrompt);
    if (!hasSamePrompt)
        other.tracks[0].prompt = "the other session";
    const juce::String expected(other.tracks[0].prompt);
    field.setText("a text for the old session"); // JUCE tells it later, with a message
    host.setState(saveSession(other));
    SECTION("the message comes before the update of the view") {
        field.onTextChange();
    }
    SECTION("the message comes with the update or after it") {}
    CHECK(juce::String(host.session().tracks[0].prompt) == expected);
    host.update();
    CHECK(juce::String(host.session().tracks[0].prompt) == expected);
    CHECK(field.getText() == expected);
    field.setText("a new text");
    host.update();
    CHECK(host.session().tracks[0].prompt == "a new text");
}
