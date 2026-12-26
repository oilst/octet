// The audio file in the editor (F5): the rows, the strip, the destination line, and the question before the
// first upload. The model is a fake, and no dialog of the system opens.
#include "AudioTestFiles.h"
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include "ui/AudioText.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::WithinAbs;
using Route = ModelConnection::Route;
using Key = juce::KeyPress;

namespace {

constexpr const char* kSendAudio = "Send audio";
constexpr const char* kOnlyValues = "Only measured values";

/// An open editor with the examples. The model can hear audio, and the dialog gives the files of the test.
struct Rig : AudioFiles, private FakeConnection, OpenEditor {
    Rig() : OpenEditor(FakeConnection::connection), fake(*this), model(*agent) {
        for (auto* block : findAll<TextBlock>(editor))
            block->onAnnounce = [this](const juce::String& text) { announced.add(text); };
        setModel(AudioInput::supported);
        actions().onChooseAudio = [this](auto onFile) { onFile_ = std::move(onFile); };
        // The user of this computer can hold the real key.
        question().isReturnDown = [] { return false; };
        waitUntilIdle();
        update();
    }

    TrackActions& actions() { return dynamic_cast<PluginEditor&>(editor).actions(); }
    UploadQuestion& question() { return *findAll<UploadQuestion>(editor).front(); }
    AudioSection& section() { return *findAll<AudioSection>(editor).front(); }
    AudioStrip& strip() { return *findAll<AudioStrip>(editor).front(); }
    PromptSection& prompt() { return *findAll<PromptSection>(editor).front(); }
    TrackPad& pad(std::size_t index = 0) { return padOf(editor, trackId(index)); }
    std::uint64_t trackId(std::size_t index = 0) const { return session().tracks[index].id; }

    void setModel(AudioInput input) { agent->setModels({{"fake-model", "Fake Model", true, false, input}}); }
    void useLongModelName() {
        const auto name = "Company With a Long Name: Model With a Very Long Name 3.5 405B Instruct";
        model.setModels({{"fake-model", name, true, false, AudioInput::none}});
    }
    std::optional<TrackAudio> audio(std::size_t index = 0) {
        std::optional<TrackAudio> copy;
        processor->gate().edit([&, id = trackId(index)](SessionController& c) {
            if (const auto* audio = c.audio(id))
                copy = *audio;
        });
        return copy;
    }
    /// The user selects this file in the open dialog.
    void choose(const std::string& path) {
        REQUIRE(onFile_ != nullptr);
        onFile_(juce::File(path));
    }
    void waitForClip(std::size_t index = 0) {
        REQUIRE(runUntil([&] { return audio(index) && !audio(index)->needsMeasure; }));
        update();
    }
    /// 40 seconds by default, so that the start of a clip can move.
    void load(double seconds = 40.0) {
        click(sidePanel(), "Add audio");
        choose(tone("A tone.wav", seconds));
        waitForClip();
        REQUIRE(section().isVisible());
    }
    /// A press directly after the question showed is not an answer.
    void waitForEarlyPress() { runMessages(0.55); }
    void answer(const char* button) {
        REQUIRE(question().isVisible());
        waitForEarlyPress();
        click(question(), button);
        CHECK_FALSE(question().isVisible());
    }
    bool sectionShows(const juce::String& text) {
        const auto blocks = findAll<TextBlock>(section());
        return std::any_of(blocks.begin(), blocks.end(), [&](const auto* block) {
            return block->isVisible() && block->getHeight() > 0 && block->text().contains(text);
        });
    }
    void press(int keyCode) { CHECK(pressKey(strip(), Key(keyCode))); }
    /// Puts the mouse button down (1), moves the mouse (0) or lets the button go (-1) at this time.
    void useMouse(int button, double seconds) {
        const auto x = static_cast<float>(seconds / audio()->source.duration * strip().getWidth());
        const auto event = mouseAt(strip(), {x, 10.0f}, {x, 10.0f});
        if (button > 0)
            strip().mouseDown(event);
        else if (button == 0)
            strip().mouseDrag(event);
        else
            strip().mouseUp(event);
    }
    int generateTop() {
        auto* button = findButton(sidePanel(), "Generate again");
        REQUIRE(button != nullptr);
        return sidePanel().getLocalArea(button->getParentComponent(), button->getBounds()).getY();
    }

    FakeConnection& fake;
    FakeProvider& model;
    juce::StringArray announced; // what a screen reader says

private:
    std::function<void(const juce::File&)> onFile_;
};

ModelConnection::View viewOf(Route route, std::optional<AudioInput> input) {
    ModelConnection::View view;
    view.isSetUp = true;
    view.route = route;
    view.status = {ConnectionState::connected, {}};
    view.model = "model-1";
    if (input)
        view.models = {{"model-1", "Model One", true, false, *input}};
    return view;
}

} // namespace

// --- texts ---

TEST_CASE("The destination line tells which data goes to whom (F5)") {
    const auto claude = viewOf(Route::claudeApi, AudioInput::none);
    const auto text = [](Route route, std::optional<AudioInput> input, bool isRefused = false) {
        return audioDestination(viewOf(route, input), isRefused);
    };
    CHECK(audioDestination({}, false) == "Connect a model to use this file.");
    CHECK(audioDestination({}, true) == "Connect a model to use this file.");
    CHECK(audioDestination(claude, false) ==
          "Only measured values go to the Claude API. Its models accept no audio.");
    CHECK(text(Route::openRouter, AudioInput::supported) ==
          "The audio and measured values go to OpenRouter and to a company that offers Model One.");
    CHECK(text(Route::openRouter, AudioInput::none) ==
          "Only measured values go to OpenRouter. Model One accepts no audio.");
    CHECK(text(Route::agent, AudioInput::supported) ==
          "The audio and measured values go to Google through Antigravity.");
    CHECK(text(Route::agent, AudioInput::unknown) ==
          "Measured values go to Antigravity. The audio also goes, if the default model accepts audio.");
    CHECK(text(Route::agent, AudioInput::none) ==
          "Only measured values go to Antigravity. Model One accepts no audio.");
    CHECK(text(Route::openRouter, {})
              .startsWith("Only measured values go to OpenRouter. GrooveLM does not know if "));
    CHECK(text(Route::openRouter, {}).endsWith(" accepts audio."));
    for (const auto input : {AudioInput::none, AudioInput::unknown, AudioInput::supported})
        CHECK(text(Route::agent, input, true) ==
              "Only measured values go to Antigravity. You selected this for this file.");
    CHECK(uploadQuestionText(viewOf(Route::openRouter, AudioInput::supported))
              .contains(" to OpenRouter and a company that offers Model One. The model can then hear it."));
    CHECK(uploadQuestionText(viewOf(Route::agent, AudioInput::unknown))
              .contains(" to Google through Antigravity. The model can then hear it."));
    CHECK(clipText(12.5, 205.0) == "0:12.5 to 0:42.5 of 3:25.0");
    CHECK(clipText(200.0, 205.0) == "3:20.0 to 3:25.0 of 3:25.0");
}

TEST_CASE("The destination line follows the connection without a change of the session (F5)") {
    Rig rig;
    rig.load();
    CHECK(rig.sectionShows("go to Google through Antigravity"));
    rig.setModel(AudioInput::none);
    CHECK(runUntil([&] { return rig.sectionShows("Fake Model accepts no audio."); }));
    rig.fake.connection->chooseRoute(Route::none);
    CHECK(runUntil([&] { return rig.sectionShows("Connect a model to use this file."); }));
}

// --- load, mode, remove ---

TEST_CASE("The rows of the audio file show only while the track has one (F5)") {
    Rig rig;
    CHECK_FALSE(rig.section().isVisible());
    const int top = rig.generateTop();
    rig.load();
    CHECK(rig.generateTop() > top);
    CHECK(rig.audio()->source.name == "A tone.wav");
    CHECK(rig.audio()->mode == AudioMode::match);
    CHECK(findButton(rig.sidePanel(), "Add audio") == nullptr);

    click(rig.sidePanel(), "Imitate");
    CHECK(rig.audio()->mode == AudioMode::imitate);
    click(rig.sidePanel(), "Change audio"); // keeps the mode
    CHECK(rig.audio()->source.name == "A tone.wav"); // the dialog is open
    rig.choose(rig.tone("B.wav", 1.0));
    rig.waitForClip();
    CHECK(rig.audio()->source.name == "B.wav");
    CHECK(rig.audio()->mode == AudioMode::imitate);

    click(rig.pad(1), "Generate track 2 again"); // selects the other track
    CHECK_FALSE(rig.section().isVisible());
}

TEST_CASE("The host hears nothing from the audio file (F5, H6)") {
    Rig rig;
    rig.log.clear();
    const auto before = rig.state();
    rig.load();
    click(rig.sidePanel(), "Imitate");
    rig.press(Key::rightKey);
    runMessages(0.4);
    rig.waitForClip();
    CHECK_THAT(rig.audio()->source.start, WithinAbs(0.5, 1e-9));
    click(rig.sidePanel(), "Remove");
    CHECK_FALSE(rig.audio());
    CHECK(rig.log.projectChanges == 0);
    CHECK(rig.state() == before);
}

TEST_CASE("A file that GrooveLM cannot read shows the error, and the user can remove it (F5)") {
    Rig rig;
    click(rig.sidePanel(), "Add audio");
    rig.choose(rig.presetFolder.getFullPathName().toStdString()); // it does not exist
    rig.waitForClip();
    CHECK(rig.sectionShows("GrooveLM cannot open the file. Load it again."));
    CHECK_FALSE(rig.strip().isEnabled());
    CHECK_FALSE(rig.sectionShows("Antigravity")); // no clip can go out
    click(rig.sidePanel(), "Remove");
    CHECK_FALSE(rig.section().isVisible());
}

TEST_CASE("A file from a dialog of a different time does nothing (F5)") {
    Rig rig;
    const auto path = rig.tone("late.wav", 1.0);
    SECTION("a different session") {
        click(rig.sidePanel(), "Add audio");
        rig.setState(rig.state()); // the same tracks with the same ids
        rig.choose(path);
        rig.update();
        CHECK_FALSE(rig.audio());
    }
    SECTION("the track is gone") {
        const auto id = rig.trackId();
        click(rig.sidePanel(), "Add audio");
        rig.processor->editSession([&](SessionController& c) { c.removeTrack(id); });
        rig.choose(path);
        rig.update();
        CHECK_FALSE(rig.audio());
    }
}

TEST_CASE("The second click of a double-click on Remove hits nothing (F5)") {
    Rig rig;
    rig.load();
    const int top = rig.generateTop();
    click(rig.sidePanel(), "Remove");
    CHECK_FALSE(rig.section().isVisible());
    CHECK(rig.generateTop() == top);
    runMessages(0.6);
    CHECK(rig.generateTop() < top);
}

TEST_CASE("The place of a removed file does not stay for a different track (F5)") {
    Rig rig;
    const int top = rig.generateTop();
    rig.load();
    click(rig.sidePanel(), "Remove");
    rig.actions().select(rig.trackId(1));
    rig.update();
    CHECK(rig.generateTop() == top);
}

// --- keyboard and screen reader (U6) ---

TEST_CASE("Each control of the audio file has a name and works with the keyboard (F5, U6)") {
    Rig rig;
    rig.load();
    FakeWindow window(rig.editor);
    window.activate();
    const auto focused = [] {
        auto* component = juce::Component::getCurrentlyFocusedComponent();
        return component == nullptr ? juce::String() : component->getTitle();
    };
    auto* match = findButton(rig.sidePanel(), "Match the audio file, track 1");
    REQUIRE(match != nullptr);
    match->grabKeyboardFocus();
    window.press(Key::tabKey); // the switch is one stop
    CHECK(focused() == "Remove the audio file, track 1");
    window.press(Key::tabKey);
    CHECK(focused() == "Start of the clip, track 1");
    match->grabKeyboardFocus();
    window.press(Key::returnKey); // selects the other half, and the focus follows
    CHECK(rig.audio()->mode == AudioMode::imitate);
    CHECK(focused() == "Imitate the audio file, track 1");
    window.press(Key::returnKey);
    CHECK(rig.audio()->mode == AudioMode::match);
    window.press(Key::tabKey);
    window.press(Key::returnKey);
    CHECK_FALSE(rig.audio());
    CHECK(focused() == "Add audio, track 1");
    for (auto* button : findAll<juce::TextButton>(rig.prompt())) {
        CAPTURE(button->getButtonText());
        CHECK(button->getTooltip().isNotEmpty());
    }
}

TEST_CASE("The strip is a slider for the start of the clip (F5, U6)") {
    Rig rig;
    rig.load();
    auto& strip = rig.strip();
    const auto handler = strip.createAccessibilityHandler();
    CHECK(handler->getRole() == juce::AccessibilityRole::slider);
    auto* value = handler->getValueInterface();
    REQUIRE(value != nullptr);
    CHECK(value->getCurrentValueAsString() == "0:00.0 to 0:30.0 of 0:40.0");
    CHECK_THAT(value->getRange().getMaximumValue(), WithinAbs(39.8, 1e-9));
    const auto after = [&](int key) {
        rig.press(key);
        return strip.start();
    };
    CHECK_THAT(after(Key::leftKey), WithinAbs(0.0, 1e-9));
    CHECK_THAT(after(Key::rightKey), WithinAbs(0.5, 1e-9));
    CHECK_THAT(after(Key::pageUpKey), WithinAbs(5.5, 1e-9));
    CHECK_THAT(after(Key::leftKey), WithinAbs(5.0, 1e-9));
    CHECK_THAT(after(Key::pageDownKey), WithinAbs(0.0, 1e-9));
    CHECK_THAT(after(Key::endKey), WithinAbs(39.8, 1e-9));
    CHECK(value->getCurrentValueAsString() == "0:39.8 to 0:40.0 of 0:40.0");
    CHECK_THAT(after(Key::homeKey), WithinAbs(0.0, 1e-9));
    value->setValue(12.34);
    CHECK_THAT(strip.start(), WithinAbs(12.3, 1e-9));
    CHECK_FALSE(strip.keyPressed(Key(Key::spaceKey))); // for the transport (A1)
    CHECK_FALSE(strip.keyPressed(Key(Key::leftKey, juce::ModifierKeys::commandModifier, 0)));
}

TEST_CASE("A screen reader tells the destination of each new file, but not again for each start (F5, U6)") {
    Rig rig;
    rig.load();
    CHECK(rig.announced.size() == 1);
    CHECK(rig.announced[0].contains("go to Google through Antigravity"));
    rig.press(Key::rightKey);
    runMessages(0.4);
    rig.waitForClip();
    CHECK(rig.announced.size() == 1);
    SECTION("the same file again with Change audio") {
        click(rig.sidePanel(), "Change audio");
    }
    SECTION("the same file again after Remove") {
        click(rig.sidePanel(), "Remove");
        rig.update();
        click(rig.sidePanel(), "Add audio");
    }
    rig.choose(rig.path("A tone.wav"));
    rig.waitForClip();
    CHECK(rig.announced.size() == 2);
    rig.actions().generate(rig.trackId());
    CHECK(rig.announced.size() == 3);
    CHECK(rig.announced[2].startsWith("GrooveLM can send the selected part of the file"));
}

TEST_CASE("A screen reader also tells a removed file that comes back very fast (F5, U6)") {
    Rig rig;
    rig.load();
    const auto audio = rig.audio();
    click(rig.sidePanel(), "Remove");
    rig.update();
    rig.announced.clear();
    rig.processor->gate().edit([&](SessionController& c) { // the interface does not see the measurement
        AudioResult result;
        result.source = audio->source;
        result.clip = audio->clip;
        c.finishAudio(rig.trackId(), c.startAudio(rig.trackId(), audio->source, true), std::move(result));
    });
    rig.update();
    CHECK(rig.announced.size() == 1);
}

// --- the movement of the start ---

TEST_CASE("GrooveLM measures the clip only after the last movement of the start (F5)") {
    Rig rig;
    rig.load();
    int calls = 0;
    const auto send = rig.strip().onStart;
    rig.strip().onStart = [&](double seconds) {
        ++calls;
        send(seconds);
    };
    rig.useMouse(1, 4.0);
    for (int i = 0; i < 5; ++i) {
        rig.useMouse(0, 5.0 + i);
        runMessages(0.05);
    }
    rig.useMouse(-1, 9.0);
    CHECK(calls == 0);
    CHECK_THAT(rig.strip().start(), WithinAbs(9.0, 0.11)); // the strip leads
    CHECK_THAT(rig.audio()->source.start, WithinAbs(0.0, 1e-9));
    runMessages(0.4);
    CHECK(calls == 1);
    rig.waitForClip();
    CHECK_THAT(rig.audio()->source.start, WithinAbs(rig.strip().start(), 1e-9));
    rig.useMouse(1, 9.0); // the same place
    rig.useMouse(-1, 9.0);
    runMessages(0.4);
    CHECK(calls == 1);
}

TEST_CASE("A new view during a drag does not move the start (F5)") {
    Rig rig;
    rig.load();
    rig.useMouse(1, 6.0);
    const double start = rig.strip().start();
    runMessages(0.4); // the measurement of this start begins during the drag
    rig.useMouse(0, 8.0);
    rig.waitForClip();
    CHECK_THAT(rig.strip().start(), WithinAbs(8.0, 0.11));
    CHECK(rig.strip().start() != start);
    rig.useMouse(-1, 8.0);
    runMessages(0.4);
    rig.waitForClip();
    CHECK_THAT(rig.audio()->source.start, WithinAbs(8.0, 0.11));
}

TEST_CASE("The mouse wheel on the strip scrolls the panel and does not move the start (F5)") {
    Rig rig;
    rig.editor.setSize(800, 512);
    rig.load();
    juce::Viewport* panel = rig.strip().findParentComponentOfClass<juce::Viewport>();
    REQUIRE(panel != nullptr);
    REQUIRE(panel->getViewedComponent()->getHeight() > panel->getHeight());
    rig.press(Key::pageUpKey);
    const double start = rig.strip().start();
    juce::MouseWheelDetails wheel;
    wheel.deltaY = panel->getViewPositionY() > 0 ? 0.2f : -0.2f;
    const int before = panel->getViewPositionY();
    rig.strip().mouseWheelMove(mouseAt(rig.strip(), {10.0f, 10.0f}, {10.0f, 10.0f}), wheel);
    CHECK(panel->getViewPositionY() != before);
    CHECK_THAT(rig.strip().start(), WithinAbs(start, 1e-9));
}

TEST_CASE("The last start is not lost and goes to its own track (F5)") {
    Rig rig;
    rig.load();
    rig.press(Key::pageUpKey);
    const auto startOfFirst = [&] {
        const auto audio = rig.audio();
        return audio->pending ? audio->pending->source.start : audio->source.start;
    };
    SECTION("the user selects a different track") {
        rig.actions().select(rig.trackId(1));
        runMessages(0.1);
        CHECK_FALSE(rig.audio(1));
    }
    SECTION("the editor closes") {
        rig.closeEditor();
    }
    SECTION("the user generates") {
        rig.actions().generate(rig.trackId());
        CHECK(rig.model.requests().empty()); // the clip of the new start is not ready
        CHECK_FALSE(rig.question().isVisible());
    }
    CHECK_THAT(startOfFirst(), WithinAbs(5.0, 1e-9));
}

TEST_CASE("The controls do not move during a measurement (F5)") {
    Rig rig;
    const bool isLongText = GENERATE(false, true);
    rig.editor.setSize(isLongText ? 800 : 1600, isLongText ? 512 : 1024);
    if (isLongText)
        rig.useLongModelName();
    rig.load();
    const int top = rig.generateTop();
    rig.processor->gate().edit([&](SessionController& c) { // no job, so the measurement does not end
        auto source = c.audio(rig.trackId())->source;
        source.start = 2.0;
        c.startAudio(rig.trackId(), std::move(source), false);
    });
    rig.update();
    CHECK(rig.sectionShows("GrooveLM measures the file..."));
    CHECK(rig.generateTop() == top);
    if (isLongText)
        return;
    // An error with two lines has the same place.
    rig.processor->gate().edit([&](SessionController& c) { c.removeAudio(rig.trackId()); });
    rig.actions().loadAudio(rig.trackId());
    REQUIRE(rig.file("text.wav").replaceWithText("This is not a sound."));
    rig.choose(rig.path("text.wav"));
    rig.waitForClip();
    CHECK(rig.sectionShows("GrooveLM cannot read this file."));
    CHECK(rig.generateTop() == top);
}

TEST_CASE("The controls also do not move if a measurement starts after an error (F5)") {
    Rig rig;
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1180, 756));
    CAPTURE(width);
    rig.editor.setSize(width, height);
    rig.load();
    // The clip from before stays, so the error and the destination show.
    rig.actions().loadAudio(rig.trackId());
    REQUIRE(rig.file("text.wav").replaceWithText("This is not a sound."));
    rig.choose(rig.path("text.wav"));
    rig.waitForClip();
    REQUIRE(rig.sectionShows("GrooveLM cannot read this file."));
    REQUIRE(rig.sectionShows("go to Google through Antigravity"));
    const int top = rig.generateTop();
    std::uint64_t job = 0;
    const auto measure = [&](std::size_t track) { // no job of the loader, so the measurement does not end
        rig.processor->gate().edit([&](SessionController& c) {
            octet::AudioSource source;
            source.path = "none";
            job = c.startAudio(rig.trackId(track), std::move(source), true);
        });
        rig.update();
    };
    measure(0);
    CHECK(rig.sectionShows("GrooveLM measures the file..."));
    CHECK(rig.generateTop() == top);
    // The place is only for this track.
    rig.processor->gate().edit([&](SessionController& c) {
        AudioResult result;
        result.error = "GrooveLM cannot read this file. Use a WAV, AIFF, FLAC, MP3 or M4A file without "
                       "copy protection.";
        c.finishAudio(rig.trackId(), job, std::move(result));
    });
    rig.update();
    CHECK(rig.generateTop() == top);
    measure(1);
    rig.actions().select(rig.trackId(1));
    rig.update();
    CHECK(rig.generateTop() < top);
}

TEST_CASE("The strip paints only after a change (F5)") {
    struct Counter final : juce::CachedComponentImage {
        explicit Counter(int& number) : count(number) {}
        void paint(juce::Graphics&) override {}
        bool invalidateAll() override { return ++count > 0; }
        bool invalidate(const juce::Rectangle<int>&) override { return ++count > 0; }
        void releaseResources() override {}
        int& count;
    };
    Rig rig;
    rig.load();
    int count = 0;
    rig.strip().setCachedComponentImage(new Counter(count)); // the strip deletes it
    count = 0; // JUCE paints the component again for the new image
    rig.processor->editSession([&](SessionController& c) { c.setVolume(rig.trackId(), 0.3f); });
    rig.update();
    CHECK(count == 0);
    rig.press(Key::rightKey);
    CHECK(count > 0);
    count = 0;
    rig.press(Key::homeKey);
    CHECK(count > 0);
    count = 0;
    rig.press(Key::homeKey); // it is there already
    CHECK(count == 0);
    rig.strip().setCachedComponentImage(nullptr);
}

// --- layout ---

TEST_CASE("The rows of the audio file have space at each window size (F5, U8)") {
    Rig rig;
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1180, 756), std::pair(1600, 1024));
    CAPTURE(width);
    rig.editor.setSize(width, height);
    rig.useLongModelName();
    rig.load();
    rig.processor->editSession([&](SessionController& c) { c.setAdapt(rig.trackId(), true); });
    rig.update();
    const auto font = theme::font(theme::typeSmall, true);
    for (const char* name : {"Match", "Imitate", "Remove", "Change audio"}) {
        CAPTURE(name);
        auto* button = findButton(rig.sidePanel(), name);
        REQUIRE(button != nullptr);
        CHECK(button->getWidth() > juce::GlyphArrangement::getStringWidthInt(font, name) + 8);
        CHECK(button->getHeight() == theme::smallControlHeight);
    }
    for (auto* block : findAll<TextBlock>(rig.section())) // no text is cut
        CHECK((!block->isVisible() || block->getHeight() >= block->heightFor(block->getWidth())));
    // Each part is in its parent, and no part covers a different one.
    for (juce::Component* parent : {static_cast<juce::Component*>(&rig.prompt()),
                                    static_cast<juce::Component*>(&rig.section())}) {
        std::vector<juce::Component*> parts;
        for (auto* child : parent->getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                parts.push_back(child);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            CAPTURE(parts[i]->getTitle());
            CHECK(parent->getLocalBounds().contains(parts[i]->getBounds()));
            for (std::size_t j = i + 1; j < parts.size(); ++j)
                CHECK_FALSE(parts[i]->getBounds().intersects(parts[j]->getBounds()));
        }
    }
}

// --- the question before the first upload ---

TEST_CASE("Send audio stores the permission, and GrooveLM asks only one time (F5)") {
    Rig rig;
    rig.load();
    const auto id = rig.trackId();
    const bool isOnPad = GENERATE(false, true);
    if (isOnPad)
        click(rig.pad(), "Generate track 1 again");
    else
        click(rig.sidePanel(), "Generate again");
    CHECK(rig.question().isVisible());
    CHECK(rig.model.requests().empty());
    rig.waitForEarlyPress();
    rig.actions().generate(id); // a second click has no effect, so the next press is an answer
    CHECK(rig.model.requests().empty());
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    click(rig.question(), kSendAudio);
    CHECK_FALSE(rig.question().isVisible());
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().clip != nullptr);
    CHECK(rig.fake.connection->mayUploadAudio());
    CHECK(ModelConnection(rig.fake.partsOfOtherProgram()).mayUploadAudio()); // from the settings file

    rig.actions().cancel(id);
    rig.waitUntilIdle();
    rig.actions().generate(id);
    CHECK_FALSE(rig.question().isVisible());
    REQUIRE(rig.model.waitForRequests(2));
    CHECK(rig.model.lastRequest().clip != nullptr);
}

TEST_CASE("Send audio is only an answer about the provider in the question (F5)") {
    Rig rig;
    auto& router = *rig.fake.router;
    rig.fake.routerKeys->write(FakeRouter::kGoodKey);
    rig.load();
    click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.question().isVisible());
    const auto asksAbout = [&](const char* text) {
        const auto blocks = findAll<TextBlock>(rig.question());
        return std::any_of(blocks.begin(), blocks.end(),
                           [&](const auto* block) { return block->text().contains(text); });
    };
    CHECK(asksAbout("Google through Antigravity"));
    rig.waitForEarlyPress();
    // A different instance of GrooveLM changes the provider while the question is open.
    const auto input = GENERATE(AudioInput::supported, AudioInput::none);
    router.setModels({{"router-model", "Router Model", true, false, input}});
    ModelConnection(rig.fake.partsOfOtherProgram()).chooseRoute(Route::openRouter);
    click(rig.question(), kSendAudio);
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    if (input == AudioInput::supported) {
        CHECK(rig.question().isVisible());
        CHECK(asksAbout("OpenRouter and a company that offers Router Model"));
        CHECK(router.requests().empty());
        rig.answer(kSendAudio);
        CHECK(rig.fake.connection->mayUploadAudio());
    }
    CHECK_FALSE(rig.question().isVisible());
    REQUIRE(runUntil([&] { return !router.requests().empty(); }));
    CHECK((router.requests()[0].clip != nullptr) == (input == AudioInput::supported));
    CHECK(rig.model.requests().empty());
}

TEST_CASE("Only measured values applies to this file only (F5)") {
    Rig rig;
    rig.load();
    click(rig.sidePanel(), "Generate again");
    rig.answer(kOnlyValues);
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().clip == nullptr);
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    CHECK(rig.sectionShows("You selected this for this file."));
    rig.actions().cancel(rig.trackId());
    rig.waitUntilIdle();
    rig.actions().generate(rig.trackId());
    CHECK_FALSE(rig.question().isVisible());
    REQUIRE(rig.model.waitForRequests(2));
    rig.actions().cancel(rig.trackId());
    rig.waitUntilIdle();

    rig.actions().loadAudio(rig.trackId());
    rig.choose(rig.tone("next.wav", 1.0));
    rig.waitForClip();
    rig.actions().generate(rig.trackId());
    CHECK(rig.question().isVisible());
}

TEST_CASE("Cancel of the question changes nothing (F5)") {
    Rig rig;
    rig.load();
    FakeWindow window(rig.editor);
    window.activate();
    auto* generate = findButton(rig.sidePanel(), "Generate again");
    generate->grabKeyboardFocus();
    window.press(Key::returnKey);
    REQUIRE(rig.question().isVisible());
    if (GENERATE(false, true))
        window.press(Key::escapeKey);
    else
        rig.answer("Cancel");
    CHECK_FALSE(rig.question().isVisible());
    CHECK(generate->hasKeyboardFocus(false));
    CHECK(rig.model.requests().empty());
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    CHECK_FALSE(rig.audio()->isUploadRefused);
    window.press(Key::returnKey); // GrooveLM asks again
    CHECK(rig.question().isVisible());
}

TEST_CASE("GrooveLM asks only if the next request can have audio (F5)") {
    Rig rig;
    SECTION("no file") {
        click(rig.sidePanel(), "Generate again");
    }
    SECTION("the model accepts no audio") {
        rig.setModel(AudioInput::none);
        rig.load();
        click(rig.sidePanel(), "Generate again");
    }
    CHECK_FALSE(rig.question().isVisible());
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().clip == nullptr);
}

TEST_CASE("GrooveLM also asks if it does not know the default model (F5)") {
    Rig rig;
    rig.setModel(AudioInput::unknown);
    rig.load();
    click(rig.sidePanel(), "Generate again");
    CHECK(rig.question().isVisible());
}

TEST_CASE("The keyboard stays in the question, and Return is Send audio (F5, U6)") {
    Rig rig;
    rig.load();
    FakeWindow window(rig.editor);
    window.activate();
    findButton(rig.sidePanel(), "Generate again")->grabKeyboardFocus();
    window.press(Key::returnKey);
    REQUIRE(rig.question().isVisible());
    CHECK(findButton(rig.question(), kSendAudio)->hasKeyboardFocus(false));
    std::vector<juce::Component*> stops;
    for (int i = 0; i < 4; ++i) {
        window.press(Key::tabKey);
        stops.push_back(juce::Component::getCurrentlyFocusedComponent());
        CHECK(rig.question().isParentOf(stops.back()));
    }
    CHECK(stops[0] != stops[1]);
    CHECK(stops[1] != stops[2]);
    CHECK(stops[3] == stops[0]);
    const auto tracks = rig.session().tracks.size();
    window.press('z', juce::ModifierKeys::commandModifier); // not for the session behind the question
    CHECK(rig.session().tracks.size() == tracks);
    CHECK_FALSE(rig.sidePanel().isAccessible());
    rig.waitForEarlyPress();
    findButton(rig.question(), kSendAudio)->grabKeyboardFocus();
    window.press(Key::returnKey);
    CHECK_FALSE(rig.question().isVisible());
    CHECK(rig.sidePanel().isAccessible());
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().clip != nullptr);
}

TEST_CASE("Return is Send audio, also if no button of the question has the focus (F5, U6)") {
    Rig rig;
    rig.load();
    rig.actions().generate(rig.trackId());
    const Key returnKey(Key::returnKey);
    CHECK(rig.question().keyPressed(returnKey)); // too early
    CHECK(rig.question().isVisible());
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    rig.waitForEarlyPress();
    CHECK(rig.question().keyPressed(returnKey));
    CHECK_FALSE(rig.question().isVisible());
    CHECK(rig.fake.connection->mayUploadAudio());
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().clip != nullptr);
}

TEST_CASE("An early press does not send audio (F5)") {
    Rig rig;
    rig.load();
    SECTION("a double-click on Generate") {
        rig.actions().generate(rig.trackId());
        findButton(rig.question(), kSendAudio)->onClick();
    }
    SECTION("a Return key that the user holds") {
        bool isDown = true;
        rig.question().isReturnDown = [&] { return isDown; };
        rig.actions().generate(rig.trackId());
        runMessages(1.0);
        click(rig.question(), kSendAudio);
        CHECK(rig.question().isVisible());
        isDown = false;
        rig.question().keyStateChanged(false);
    }
    CHECK(rig.question().isVisible());
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    CHECK(rig.model.requests().empty());
    rig.answer(kSendAudio);
    CHECK(rig.model.waitForRequests(1));
}

TEST_CASE("The question closes without an answer if its track, its session or the editor is gone (F5)") {
    Rig rig;
    rig.load();
    const auto id = rig.trackId();
    rig.actions().generate(id);
    REQUIRE(rig.question().isVisible());
    // The user can also press a button before the interface sees the change.
    const auto* button = GENERATE(as<const char*>(), nullptr, kSendAudio, kOnlyValues);
    const auto answer = [&] {
        if (button != nullptr)
            findButton(rig.question(), button)->onClick();
        rig.update();
        CHECK_FALSE(rig.question().isVisible());
        CHECK(rig.sidePanel().isAccessible());
    };
    rig.waitForEarlyPress();
    SECTION("the track") {
        rig.processor->editSession([&](SessionController& c) { c.removeTrack(id); });
        answer();
    }
    SECTION("the session") {
        rig.setState(rig.state()); // the same tracks with the same ids
        answer();
    }
    SECTION("the editor") {
        rig.closeEditor();
        rig.openEditor();
    }
    rig.update();
    CHECK_FALSE(rig.fake.connection->mayUploadAudio());
    CHECK(rig.model.requests().empty());
}
