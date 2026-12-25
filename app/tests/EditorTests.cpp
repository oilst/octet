// The editor, without a window (requirements U1 to U8, K3 to K5). The tests send the events of the mouse and
// the keyboard directly to the components.
#include "ShellTestSupport.h"
#include "ui/PluginEditor.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

using Catch::Approx;
using namespace octet;
using namespace octet::test;
using Param = PluginProcessor::Param;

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

/// Sends the key to the component and then to its parents until one uses it, as JUCE does.
void pressKey(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* component = &focused; component != nullptr; component = component->getParentComponent())
        if (component->keyPressed(key))
            return;
}

TrackPad& padOf(juce::Component& editor, std::uint64_t trackId) {
    const auto pads = findAll<TrackPad>(editor);
    const auto found =
        std::find_if(pads.begin(), pads.end(), [&](const auto* pad) { return pad->trackId() == trackId; });
    REQUIRE(found != pads.end());
    return **found;
}

struct OpenEditor : Host {
    OpenEditor() : editor(openEditor()) { update(); }
    void update() { runMessages(0.1); }
    SidePanel& sidePanel() { return *findAll<SidePanel>(editor).front(); }

    juce::AudioProcessorEditor& editor;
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
    prompt.setPrompt(1, "a");
    field.setText("ab");
    prompt.setPrompt(1, "a"); // an update of the session before the message about the new text
    CHECK(field.getText() == "ab");
    runMessages(0.05);
    CHECK(sent == juce::StringArray("ab"));
    prompt.setPrompt(1, "z");
    CHECK(field.getText() == "z");
    prompt.setPrompt(2, "q");
    CHECK(field.getText() == "q");
}
