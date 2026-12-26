// The generation in the editor: Generate, the phases, the prompt, the pads, the header and the version list
// (requirements G1, G2, G6, G10, G11, U1, U2, U4, U6, M6, M8), and the choices for the harmony (F2) and for
// the change of the current sound (F4). The model is a fake.
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include "ModelAnswer.h"
#include "octet/core/PartJson.h"
#include "ui/OctetLookAndFeel.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;
using Route = ModelConnection::Route;

namespace {

const juce::KeyPress kCommandReturn(juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0);

/// An open editor whose first track is ready. The test gives the answers of the model.
struct Rig : private FakeConnection, OpenEditor {
    Rig() : OpenEditor(FakeConnection::connection), fake(*this), model(*agent) {
        waitUntilIdle();
        update();
    }

    Track track(std::size_t index = 0) const { return session().tracks[index]; }
    std::string part() const { return toAnswer(writePart(track().current()->part, "")); }
    /// The same part, but knob 4 does nothing (K7).
    std::string partWithSilentKnob() const {
        auto part = track().current()->part;
        for (auto& section : part.code)
            section.text = juce::String(section.text).replace("kK4", "0.3").toStdString();
        return toAnswer(writePart(part, ""));
    }
    /// Generates version 2, which plays while the model repairs its knob 4.
    void startRepair() {
        model.answer(partWithSilentKnob());
        click(sidePanel(), "Generate again");
        REQUIRE(runUntil([&] { return track().versions.size() == 2 && padShows("repairing"); }));
        REQUIRE(model.waitForRequests(2));
    }
    juce::Button* versionRow(const juce::String& name) {
        return findButton(*findAll<VersionList>(editor).front(), name);
    }
    juce::TextEditor& promptField() {
        return *findAll<juce::TextEditor>(*findAll<PromptSection>(editor).front()).back();
    }
    void typePrompt(const juce::String& text) {
        promptField().setText(text);
        update();
    }
    void answerNames(const std::string& prompt, bool replaced) {
        model.answer(R"({"prompt":")" + prompt + R"(","replaced":)" + (replaced ? "true}" : "false}"));
    }
    juce::ToggleButton& harmonyBox() { return *findAll<juce::ToggleButton>(sidePanel())[0]; }
    juce::ToggleButton& adaptBox() { return *findAll<juce::ToggleButton>(sidePanel())[1]; }
    juce::ToggleButton& compositionBox() { return *findAll<juce::ToggleButton>(sidePanel())[2]; }
    void setAdapt(bool isOn) {
        processor->editSession([&, id = track().id](SessionController& c) { c.setAdapt(id, isOn); });
        update();
    }
    /// The first track gets version 2, which a model wrote from the prompt of the example. Adapt is then on.
    void playGenerated() {
        model.answer(part());
        click(sidePanel(), "Generate again");
        REQUIRE(waitForPad("generated v2"));
    }
    TrackPad& pad(std::size_t index = 0) { return padOf(editor, track(index).id); }
    /// The state is a part of the accessible name of the pad.
    bool padShows(const juce::String& state) { return (pad().getTitle() + ",").contains(", " + state + ","); }
    bool waitForPad(const juce::String& state) {
        return runUntil([&] { return padShows(state); });
    }
    /// Is there a visible text block with this text in the side panel?
    bool panelShows(const juce::String& text) {
        const auto blocks = findAll<TextBlock>(sidePanel());
        return std::any_of(blocks.begin(), blocks.end(), [&](const auto* block) {
            return block->isVisible() && block->getHeight() > 0 && block->text().contains(text);
        });
    }

    FakeConnection& fake;
    FakeProvider& model;
};

} // namespace

// --- Generate ---

TEST_CASE("Generate shows each phase, and Cancel is in its place during the work") { // G1, G10, G11, U4
    Rig rig;
    rig.typePrompt("dry drums");
    CHECK(findButton(rig.sidePanel(), "Generate") != nullptr);
    click(rig.sidePanel(), "Generate");
    CHECK(rig.waitForPad("reading the prompt"));
    CHECK(findButton(rig.sidePanel(), "Generate") == nullptr);
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    CHECK(findButton(rig.header(), "Model: working") != nullptr);

    rig.answerNames("dry drums", false);
    CHECK(rig.waitForPad("writing"));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    rig.model.answer("This is not a track.");
    CHECK(rig.waitForPad("repairing"));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    rig.model.answer(rig.part());
    CHECK(rig.waitForPad("repaired v2"));
    CHECK(findButton(rig.sidePanel(), "Cancel") == nullptr);
    CHECK(findButton(rig.sidePanel(), "Adapt") != nullptr); // F4
    CHECK(rig.log.projectChanges > 0);
}

TEST_CASE("Cancel stops the request and the version continues") { // G10
    Rig rig;
    click(rig.sidePanel(), "Generate again"); // the prompt of the example
    REQUIRE(rig.waitForPad("writing"));
    const bool isOnPad = GENERATE(false, true);
    if (isOnPad)
        click(rig.pad(), "Cancel the work on track 1");
    else
        click(rig.sidePanel(), "Cancel");
    CHECK(rig.waitForPad("example v1"));
    CHECK(runUntil([&] { return rig.model.cancelledRequests() == 1; }));
    CHECK(findButton(rig.pad(), "Generate track 1 again") != nullptr);
}

TEST_CASE("The button says again only for the prompt of the current version") { // U4
    Rig rig;
    const auto prompt = juce::String(rig.track().prompt);
    CHECK(findButton(rig.sidePanel(), "Generate again") != nullptr);
    rig.typePrompt(prompt + " x");
    CHECK(findButton(rig.sidePanel(), "Generate") != nullptr);
    rig.typePrompt(prompt);
    CHECK(findButton(rig.sidePanel(), "Generate again") != nullptr);
}

TEST_CASE("Command and Return generate with the text that the user typed at the last moment") { // G1
    Rig rig;
    auto& field = rig.promptField();
    field.setText("dry drums"); // JUCE tells the change later, with a message
    REQUIRE(rig.track().prompt != "dry drums");
    CHECK(pressKey(field, kCommandReturn));
    CHECK(rig.track().prompt == "dry drums");
    CHECK(field.getText() == "dry drums"); // no new line
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().prompt.find("dry drums") != std::string::npos);

    REQUIRE(rig.waitForPad("reading the prompt"));
    CHECK(pressKey(field, kCommandReturn)); // the button is Cancel now
    rig.update();
    CHECK(rig.model.requests().size() == 1);
}

TEST_CASE("The button on a pad also uses the last text of the prompt field") { // U2
    Rig rig;
    rig.promptField().setText("dry drums");
    auto* button = findButton(rig.pad(), "Generate track 1 again");
    REQUIRE(button != nullptr);
    button->onClick();
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().prompt.find("dry drums") != std::string::npos);
}

TEST_CASE("Without a model, Generate opens the model screen") { // U4, U9
    Rig rig;
    rig.fake.connection->chooseRoute(Route::none);
    rig.update();
    REQUIRE_FALSE(rig.setup().isVisible());
    const int way = GENERATE(0, 1, 2);
    if (way == 0)
        click(rig.sidePanel(), "Connect a model");
    else if (way == 1)
        click(rig.pad(1), "Generate track 2 again");
    else
        CHECK(pressKey(rig.promptField(), kCommandReturn));
    CHECK(rig.setup().isVisible());
    CHECK(rig.model.requests().empty());
    CHECK(rig.padShows("example v1"));
}

// --- the work of the user during a generation ---

TEST_CASE("A version plays while the model repairs a knob, and the pad and the panel tell it") { // K7, G11
    Rig rig;
    rig.startRepair();
    CHECK(rig.track().currentVersion == 1);
    CHECK(rig.versionRow("Version 2, generated, plays now") != nullptr);
    CHECK(rig.panelShows("does not change the sound. GrooveLM repairs the part while version 2 plays."));
    CHECK(rig.pad().getTooltip().contains("GrooveLM repairs the part while version 2 plays."));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    CHECK(findButton(rig.header(), "Model: working") != nullptr);

    if (GENERATE(true, false)) {
        rig.model.answer(rig.part()); // not better: the same silent knob
        CHECK(rig.waitForPad("generated v2"));
        CHECK(rig.panelShows("is not better"));
        CHECK(rig.track().versions.size() == 2);
    } else {
        rig.model.answer(toAnswer(writePart(rig.track().versions[0].part, "")));
        CHECK(rig.waitForPad("repaired v3"));
        CHECK(rig.versionRow("Version 3, repaired, plays now") != nullptr);
        CHECK_FALSE(rig.panelShows("does not change the sound"));
    }
    CHECK(findButton(rig.sidePanel(), "Adapt") != nullptr); // F4
}

TEST_CASE("After a change of the user, the repaired part goes only into the list") { // K7, G9
    Rig rig;
    rig.startRepair();
    const int way = GENERATE(0, 1, 2);
    if (way == 0) {
        click(rig.sidePanel(), "Version 1, example");
        CHECK(runUntil([&] { return rig.track().currentVersion == 0; }));
        CHECK(rig.padShows("repairing"));
        CHECK(rig.panelShows("GrooveLM repairs version 2."));
    } else if (way == 1) {
        auto& knob = *findAll<KnobControl>(rig.sidePanel()).front();
        REQUIRE(knob.isEnabled());
        knob.onChange(0.9);
    } else {
        rig.processor->editSession([&](SessionController& c) { c.toggleStep(rig.track().id, 0); });
    }
    const int current = rig.track().currentVersion;
    rig.model.answer(toAnswer(writePart(rig.track().versions[0].part, "")));
    REQUIRE(runUntil([&] { return rig.track().versions.size() == 3; }));
    CHECK(rig.track().currentVersion == current);
    CHECK(runUntil([&] { return rig.panelShows("Version 3 is the repaired part. It is only in the list"); }));
    CHECK(rig.versionRow("Version 3, repaired") != nullptr);
}

TEST_CASE("Cancel during the repair keeps the version that plays") { // G10, K7
    Rig rig;
    rig.startRepair();
    if (GENERATE(true, false))
        click(rig.sidePanel(), "Cancel");
    else
        click(rig.pad(), "Cancel the work on track 1");
    CHECK(rig.waitForPad("generated v2"));
    CHECK(runUntil([&] { return rig.model.cancelledRequests() == 1; }));
    CHECK(rig.track().versions.size() == 2);
}

TEST_CASE("The user can work with the track while a generation runs") { // G9, G10
    Rig rig;
    rig.playGenerated();
    if (GENERATE(true, false))
        rig.setAdapt(false);
    click(rig.sidePanel(), rig.track().adapt == true ? "Adapt" : "Generate again");
    REQUIRE(rig.waitForPad("writing"));

    click(rig.sidePanel(), "Version 1, example");
    REQUIRE(runUntil([&] { return rig.track().currentVersion == 0; }));
    CHECK(rig.padShows("writing"));
    CHECK(rig.versionRow("Version 1, example, plays now") != nullptr);

    for (const char* name : {"Paste track", "Copy track", "Presets"}) {
        CAPTURE(name);
        auto* button = findButton(rig.sidePanel(), name);
        REQUIRE(button != nullptr);
        CHECK(button->isEnabled());
    }
    for (auto* knob : findAll<KnobControl>(rig.sidePanel()))
        if (isVisibleIn(rig.sidePanel(), *knob))
            CHECK(knob->isEnabled());

    const auto id = rig.track().id;
    if (GENERATE(true, false))
        rig.processor->editSession([&](SessionController& c) { c.loadExample(id, 1); });
    else
        rig.processor->editSession([&](SessionController& c) { c.importPart(id, rig.part()); });
    REQUIRE(runUntil([&] { return rig.track().versions.size() == 3; }));
    CHECK(runUntil([&] { return rig.padShows("writing"); }));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);

    // The new version plays when it is ready.
    rig.model.answer(toAnswer(writePart(rig.track().versions[0].part, "")));
    CHECK(rig.waitForPad("generated v4"));
}

TEST_CASE("The prompt field follows the selected version, but keeps text that the user typed") { // G9
    Rig rig;
    const auto first = rig.promptField().getText();
    rig.typePrompt("dry drums");
    rig.answerNames("dry drums", false);
    rig.model.answer(rig.part());
    click(rig.sidePanel(), "Generate");
    REQUIRE(rig.waitForPad("generated v2"));
    CHECK(rig.promptField().getText() == "dry drums");
    click(rig.sidePanel(), "Adapt"); // it waits during the next steps

    click(rig.sidePanel(), "Version 1, example");
    REQUIRE(runUntil([&] { return rig.promptField().getText() == first; }));
    click(rig.sidePanel(), "Version 2, generated");
    REQUIRE(runUntil([&] { return rig.promptField().getText() == "dry drums"; }));

    rig.typePrompt("dry drums, dark");
    click(rig.sidePanel(), "Version 1, example");
    REQUIRE(runUntil([&] { return rig.track().currentVersion == 0; }));
    rig.update();
    CHECK(rig.promptField().getText() == "dry drums, dark");
    CHECK(rig.track().prompt == "dry drums, dark");
}

TEST_CASE("A click on a version selects this version, also if the list became shorter at the start") { // G9
    Rig rig;
    const auto id = rig.track().id;
    for (int i = 1; i < kMaxVersions; ++i) {
        rig.processor->editSession([&](SessionController& c) { c.loadExample(id, 0); });
        rig.waitUntilIdle();
    }
    rig.update();
    auto* row = rig.versionRow("Version 5, example");
    REQUIRE(row != nullptr);
    const auto select = row->onClick;
    // A new version removes version 1. The view does not know it yet.
    rig.processor->editSession([&](SessionController& c) {
        c.loadExample(id, 0);
        c.waitUntilIdle();
    });
    REQUIRE(rig.track().versions.front().number == 2);
    select();
    CHECK(runUntil([&] { return rig.track().current()->number == 5; }));
}

// --- the prompt and the messages ---

TEST_CASE("The prompt field shows the text without names, and the panel tells it") { // G2
    Rig rig;
    rig.typePrompt("bass like Somebody");
    click(rig.sidePanel(), "Generate");
    rig.answerNames("round funk bass", true);
    REQUIRE(rig.waitForPad("writing"));
    CHECK(rig.promptField().getText() == "round funk bass");
    CHECK(rig.panelShows("GrooveLM replaced the names"));
}

TEST_CASE("The text without names does not replace a text that the user types") { // G2
    Rig rig;
    rig.typePrompt("bass like Somebody");
    click(rig.sidePanel(), "Generate");
    REQUIRE(rig.waitForPad("reading the prompt"));
    rig.typePrompt("a new idea");
    rig.answerNames("round funk bass", true);
    REQUIRE(rig.waitForPad("writing"));
    CHECK(rig.promptField().getText() == "a new idea");
    CHECK(rig.track().prompt == "a new idea");
}

TEST_CASE("A new text of the session does not remove letters that the session does not have yet") { // G2
    PromptSection prompt;
    juce::StringArray sent;
    prompt.onPromptChange = [&](const juce::String& text) { sent.add(text); };
    auto& field = *findAll<juce::TextEditor>(prompt).back();
    prompt.setPrompt(1, 1, "like Somebody");
    field.setText("like Somebody, dark");
    prompt.setPrompt(1, 1, "funk"); // before the message about the new text
    CHECK(field.getText() == "like Somebody, dark");
    runMessages(0.05);
    CHECK(sent == juce::StringArray("like Somebody, dark"));
}

TEST_CASE("A failure of the model shows its reason") { // G7
    Rig rig;
    rig.model.answerError("The fake model is tired.");
    click(rig.sidePanel(), "Generate again");
    CHECK(rig.waitForPad("error, plays v1"));
    CHECK(rig.panelShows("The fake model is tired."));
}

// --- the harmony of the other tracks (F2) ---

TEST_CASE("The checkbox for the harmony is on, and a click changes only the selected track") { // F2, H6
    Rig rig;
    auto& box = rig.harmonyBox();
    CHECK(box.getButtonText() == "Match harmony to existing tracks");
    CHECK(box.getTitle() == "Match harmony to existing tracks, track 1");
    CHECK(box.getTooltip() ==
          "Sends the notes of the other tracks that you hear now to the model, but no drums.");
    CHECK(box.isEnabled());
    CHECK(box.getToggleState());
    Session expected = rig.session();
    rig.log.clear();
    click(rig.sidePanel(), box.getTitle());
    CHECK_FALSE(box.getToggleState());
    CHECK(rig.log.projectChanges == 1);
    CHECK(rig.log.values.empty());
    expected.tracks[0].matchHarmony = false;
    CHECK(rig.session() == expected); // also the version and the knobs
    CHECK(rig.padShows("example v1"));

    click(rig.pad(1), "Generate track 2 again"); // it selects track 2
    CHECK(box.getTitle() == "Match harmony to existing tracks, track 2");
    CHECK(box.getToggleState());
    CHECK(box.isEnabled()); // during the work
    click(rig.sidePanel(), box.getTitle());
    CHECK_FALSE(rig.track(1).matchHarmony);
    CHECK_FALSE(rig.pad(1).getTitle().contains("example v1")); // the generation continues
    click(rig.sidePanel(), box.getTitle());
    CHECK(rig.track(1).matchHarmony);
    CHECK_FALSE(rig.track(0).matchHarmony);

    rig.fake.connection->chooseRoute(Route::none);
    rig.update();
    CHECK(box.isEnabled());
}

TEST_CASE("Without a track, the checkbox for the harmony is disabled") { // F2
    Rig rig;
    while (!rig.session().tracks.empty())
        rig.processor->editSession([id = rig.track().id](SessionController& c) { c.removeTrack(id); });
    rig.update();
    CHECK_FALSE(rig.harmonyBox().isEnabled());
}

TEST_CASE("Return changes the checkbox for the harmony, and Space does not") { // F2, A1, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    auto& box = rig.harmonyBox();
    box.grabKeyboardFocus();
    REQUIRE(box.hasKeyboardFocus(false));
    window.press(juce::KeyPress::spaceKey);
    CHECK(rig.track().matchHarmony);
    window.press(juce::KeyPress::returnKey);
    CHECK_FALSE(rig.track().matchHarmony);
    CHECK_FALSE(box.getToggleState());
    window.press(juce::KeyPress::returnKey);
    CHECK(rig.track().matchHarmony);
}

TEST_CASE("Generate sends the notes of the other tracks only if the checkbox is on") { // F2, U2, U4
    Rig rig;
    const bool matches = GENERATE(true, false);
    const bool isOnPad = GENERATE(true, false);
    if (!matches)
        click(rig.sidePanel(), rig.harmonyBox().getTitle());
    if (isOnPad)
        click(rig.pad(), "Generate track 1 again");
    else
        click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.model.waitForRequests(1));
    const auto text = juce::String::fromUTF8(rig.model.lastRequest().prompt.c_str());
    CHECK(text.contains("\n  Notes, repeated every 16 beats: ") == matches);
    CHECK(text.contains("- \"Dub chords\": 24 notes in 4 bars"));
}

TEST_CASE("The checkbox for the harmony has space for its text in the smallest window") { // F2, U8
    Rig rig;
    rig.editor.setSize(800, 512);
    auto& box = rig.harmonyBox();
    const auto font = theme::font(theme::typeSmall);
    CHECK(box.getWidth() > juce::GlyphArrangement::getStringWidthInt(font, box.getButtonText()) + 14);
    CHECK(box.getParentComponent()->getLocalBounds().contains(box.getBounds()));
    CHECK_FALSE(box.getBounds().intersects(rig.promptField().getBounds()));
    CHECK(rig.promptField().getHeight() == 64); // as before the checkbox
}

// --- adapt the current sound (F4) ---

TEST_CASE("The button tells if it adapts the sound or writes a new one") { // F4, U2, U4
    Rig rig;
    const auto shows = [&](const juce::String& text, const juce::String& nameOnPad,
                           const juce::String& tooltipOnPad) {
        CAPTURE(text);
        rig.update();
        auto* button = findButton(rig.sidePanel(), text);
        auto* buttonOnPad = findButton(rig.pad(), nameOnPad);
        REQUIRE(button != nullptr);
        REQUIRE(buttonOnPad != nullptr);
        CHECK(buttonOnPad->getTooltip() == tooltipOnPad);
        CHECK(button->getTooltip().startsWith("The model changes the sound that plays now, as the prompt "
                                              "tells (Command and Return in the prompt field). The result "
                                              "is a new version.") == text.startsWith("Adapt"));
    };
    const juce::String fromPrompt = "Generate this track from its prompt";
    const juce::String samePrompt = "Generate this track again with the same prompt";
    const juce::String adapt = "Adapt the sound of this track with its prompt";
    const auto prompt = juce::String(rig.track().prompt);
    shows("Generate again", "Generate track 1 again", samePrompt); // an example
    rig.setAdapt(true);
    shows("Adapt", "Adapt track 1", adapt);
    rig.setAdapt(false);
    rig.playGenerated();
    shows("Generate again", "Generate track 1 again", samePrompt);
    rig.setAdapt(true);
    shows("Adapt", "Adapt track 1", adapt); // the prompt describes the sound and not a change
    rig.typePrompt("darker");
    shows("Adapt", "Adapt track 1", adapt);

    rig.answerNames("darker", false);
    rig.model.answer(rig.part());
    click(rig.sidePanel(), "Adapt");
    REQUIRE(rig.waitForPad("generated v3"));
    REQUIRE(rig.track().current()->adaptedFrom == prompt.toStdString());
    shows("Adapt again", "Adapt track 1 again", "Adapt this track again with the same prompt");
    rig.typePrompt("darker, dry");
    shows("Adapt", "Adapt track 1", adapt);
    rig.typePrompt("");
    shows("Adapt", "Adapt track 1", adapt);
    rig.setAdapt(false);
    shows("Generate", "Generate track 1 again", fromPrompt);
    rig.typePrompt("darker");
    shows("Generate", "Generate track 1 again", fromPrompt); // "darker" does not describe a new sound

    rig.setAdapt(true);
    click(rig.pad(), "Adapt track 1 again");
    REQUIRE(rig.waitForPad("writing"));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    CHECK(findButton(rig.pad(), "Cancel the work on track 1") != nullptr);
    click(rig.sidePanel(), "Cancel");
    REQUIRE(rig.waitForPad("generated v3"));
    rig.fake.connection->chooseRoute(Route::none);
    rig.update();
    CHECK(findButton(rig.sidePanel(), "Connect a model") != nullptr);
    REQUIRE(findButton(rig.pad(), "Generate track 1 again") != nullptr);
    CHECK(findButton(rig.pad(), "Generate track 1 again")->getTooltip() ==
          "Connect a model to generate this track");
}

TEST_CASE("The button on a pad has a pencil while Adapt is on") { // F4, U2
    Rig rig;
    const auto picture = [&] {
        auto* button = findButton(rig.pad(), rig.track().adapt == true ? "Adapt track 1"
                                                                       : "Generate track 1 again");
        REQUIRE(button != nullptr);
        const auto image = button->createComponentSnapshot(button->getLocalBounds());
        juce::MemoryOutputStream stream;
        juce::PNGImageFormat().writeImageToStream(image, stream);
        return stream.getMemoryBlock();
    };
    const auto arrow = picture();
    rig.setAdapt(true);
    const auto pencil = picture();
    CHECK(pencil != arrow);
    rig.setAdapt(false);
    CHECK(picture() == arrow);
}

TEST_CASE("The checkboxes for Adapt change only the selected track") { // F4, H6
    Rig rig;
    CHECK(rig.adaptBox().getTitle() == "Adapt current sound, track 1");
    CHECK(rig.compositionBox().getTitle() == "Keep composition, track 1");
    CHECK(rig.adaptBox().isEnabled()); // the user can adapt an example
    CHECK_FALSE(rig.adaptBox().getToggleState());
    CHECK_FALSE(rig.compositionBox().isVisible());
    Session expected = rig.session();

    rig.log.clear();
    click(rig.sidePanel(), rig.adaptBox().getTitle());
    CHECK(rig.adaptBox().getToggleState());
    CHECK(rig.compositionBox().isVisible());
    CHECK_FALSE(rig.compositionBox().getToggleState());
    CHECK(rig.log.projectChanges == 1);
    CHECK(rig.log.values.empty());
    expected.tracks[0].adapt = true;
    CHECK(rig.session() == expected);

    click(rig.sidePanel(), rig.compositionBox().getTitle());
    CHECK(rig.compositionBox().getToggleState());
    CHECK(rig.log.projectChanges == 2);
    expected.tracks[0].keepComposition = true;
    CHECK(rig.session() == expected);

    click(rig.sidePanel(), rig.adaptBox().getTitle());
    CHECK_FALSE(rig.compositionBox().isVisible());
    CHECK(rig.track().keepComposition); // the choice comes back with Adapt
    CHECK(rig.track().adapt == false);

    click(rig.pad(1), "Generate track 2 again"); // it selects track 2
    CHECK(rig.adaptBox().getTitle() == "Adapt current sound, track 2");
    CHECK(rig.compositionBox().getTitle() == "Keep composition, track 2");
    CHECK(rig.adaptBox().isEnabled()); // during the work, for the next click
    click(rig.sidePanel(), rig.adaptBox().getTitle());
    CHECK(rig.track(1).adapt == true);
    CHECK_FALSE(rig.track(1).keepComposition);
    CHECK_FALSE(rig.pad(1).getTitle().contains("example v1")); // the generation continues
    CHECK(rig.track(0).adapt == false);
}

TEST_CASE("Without a sound for the model, the checkbox for Adapt is disabled") { // F4, S3
    Rig rig;
    const auto isDisabled = [&](const juce::String& reason) {
        rig.update();
        CHECK_FALSE(rig.adaptBox().isEnabled());
        CHECK_FALSE(rig.adaptBox().getToggleState());
        CHECK_FALSE(rig.compositionBox().isVisible());
        CHECK(rig.adaptBox().getTooltip() == reason);
    };
    CHECK(rig.adaptBox().getTooltip() ==
          "On: the model changes the sound that plays now. Off: the model writes a new sound.");
    CHECK(rig.compositionBox().getTooltip() == "On: the notes and the settings of the steps stay the same. "
                                               "Off: the model can change the notes.");
    rig.setAdapt(true);
    REQUIRE(rig.compositionBox().isVisible());
    const std::string saved = rig.processor->saveSessionText();
    SECTION("the version belongs to a different backend") {
        Session session = rig.session();
        session.tracks[0].versions[0].backendId = "other";
        REQUIRE(rig.processor->loadSessionText(saveSession(session)));
        rig.waitUntilIdle();
        isDisabled("The current version needs a different backend. Generate a new sound first.");
        CHECK(rig.track().adapt == true); // the tick comes back with a version that can be a source
        CHECK(findButton(rig.sidePanel(), "Adapt") == nullptr);
    }
    SECTION("the track is empty") {
        rig.processor->editSession([](SessionController& c) { c.newSession(); });
        rig.setAdapt(true); // the choice of the user is for the first sound
        isDisabled("This track has no sound that the model can adapt.");
        CHECK(rig.promptField().getTextToShowWhenEmpty() == "Describe an instrument and what it plays");
    }
    SECTION("there is no track") {
        while (!rig.session().tracks.empty())
            rig.processor->editSession([id = rig.track().id](SessionController& c) { c.removeTrack(id); });
        isDisabled("This track has no sound that the model can adapt.");
    }
    REQUIRE(rig.processor->loadSessionText(saved));
    rig.waitUntilIdle();
    rig.update();
    CHECK(rig.adaptBox().isEnabled());
    CHECK(rig.adaptBox().getToggleState());
}

TEST_CASE("Return changes the checkboxes for Adapt") { // F4, U6
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    rig.adaptBox().grabKeyboardFocus();
    window.press(juce::KeyPress::spaceKey);
    CHECK_FALSE(rig.track().adapt);
    window.press(juce::KeyPress::returnKey);
    CHECK(rig.track().adapt == true);
    rig.update();
    REQUIRE(rig.compositionBox().isShowing());
    rig.compositionBox().grabKeyboardFocus();
    window.press(juce::KeyPress::returnKey);
    CHECK(rig.track().keepComposition);
    rig.update();
    rig.adaptBox().grabKeyboardFocus();
    window.press(juce::KeyPress::returnKey);
    CHECK(rig.track().adapt == false);
    rig.update();
    CHECK(rig.adaptBox().hasKeyboardFocus(false)); // the row below goes away
}

TEST_CASE("Command and Return adapt the sound, and an empty prompt gives a message") { // F4, U4
    Rig rig;
    CHECK(rig.promptField().getTooltip() == "Command and Return generate or adapt the track.");
    CHECK(rig.promptField().getTextToShowWhenEmpty() == "Describe an instrument and what it plays");
    rig.setAdapt(true);
    CHECK(rig.promptField().getTextToShowWhenEmpty() ==
          "Describe the change, for example: darker, less reverb");
    rig.typePrompt("");
    CHECK(pressKey(rig.promptField(), kCommandReturn));
    rig.update();
    CHECK(rig.panelShows("The prompt is empty. Describe the change, then adapt the track."));
    CHECK(rig.model.requests().empty());

    rig.typePrompt("darker");
    rig.answerNames("darker", false);
    CHECK(pressKey(rig.promptField(), kCommandReturn));
    REQUIRE(runUntil([&] { return rig.model.requests().size() == 2; }));
    const auto text = juce::String::fromUTF8(rig.model.lastRequest().prompt.c_str());
    CHECK(text.contains("THE CURRENT SOUND\n"));
    CHECK(text.contains(juce::JSON::escapeString(rig.track().current()->part.title)));
}

TEST_CASE("All checkboxes have space in the smallest window") { // F4, U8
    Rig rig;
    rig.editor.setSize(800, 512);
    rig.setAdapt(true);
    const auto font = theme::font(theme::typeSmall);
    int bottom = rig.promptField().getBottom();
    for (auto* box : {&rig.harmonyBox(), &rig.adaptBox(), &rig.compositionBox()}) {
        CAPTURE(box->getButtonText());
        CHECK(box->isVisible());
        CHECK(box->getY() == bottom + theme::spaceS);
        CHECK(box->getHeight() == theme::smallControlHeight);
        CHECK(box->getWidth() > juce::GlyphArrangement::getStringWidthInt(font, box->getButtonText()) + 14);
        CHECK(box->getParentComponent()->getLocalBounds().contains(box->getBounds()));
        bottom = box->getBottom();
    }
    CHECK(bottom == rig.adaptBox().getParentComponent()->getHeight());
    auto* button = findButton(rig.sidePanel(), "Adapt");
    REQUIRE(button != nullptr);
    CHECK(rig.sidePanel().getLocalBounds().contains(
        rig.sidePanel().getLocalArea(button->getParentComponent(), button->getBounds())));
    CHECK(rig.promptField().getHeight() == 56); // F7: so that the names on the buttons "Lock" are visible
    rig.setAdapt(false);
    CHECK(rig.promptField().getHeight() == 64);
    CHECK(rig.adaptBox().getBottom() == rig.adaptBox().getParentComponent()->getHeight());
}

// --- pads ---

TEST_CASE("The button on a pad generates this track and selects it") { // U2
    Rig rig;
    auto& pad = rig.pad(2);
    auto* button = findButton(pad, "Generate track 3 again");
    REQUIRE(button != nullptr);
    CHECK(dynamic_cast<juce::SettableTooltipClient&>(*button).getTooltip().isNotEmpty());
    click(pad, "Generate track 3 again");
    CHECK(pad.getTitle().endsWith("writing, Texture knobs, selected"));
    REQUIRE(rig.model.waitForRequests(1));
    CHECK(rig.model.lastRequest().prompt.find(rig.track(2).prompt) != std::string::npos);
    CHECK(findButton(rig.pad(1), "Generate track 2 again") != nullptr); // the other pads do not change
}

TEST_CASE("The button on a pad without a prompt shows a message") { // U2
    Rig rig;
    rig.processor->editSession([](SessionController& c) { c.addTrack(); });
    rig.update();
    click(rig.pad(4), "Generate track 5");
    CHECK(rig.panelShows("The prompt is empty"));
    CHECK(rig.model.requests().empty());
}

// --- the tooltip at the title (F14) ---

namespace {

/// The tooltip at the title of the first pad, and at its state in the last row.
juce::String tooltipAtTitle(Rig& rig) {
    auto& pad = rig.pad();
    const int bottomOfButtons = findButton(pad, "Solo track 1")->getBottom();
    return tooltipAt(rig.editor, pad, {pad.getWidth() / 3, bottomOfButtons + 14});
}
juce::String tooltipAtState(Rig& rig) {
    auto& pad = rig.pad();
    return tooltipAt(rig.editor, pad, {pad.getWidth() / 3, pad.getHeight() - 12});
}
/// The tooltip of the part of the side panel that scrolls.
juce::String tooltipInPanel(Rig& rig, juce::Point<int> place) {
    auto& viewport = *findAll<juce::Viewport>(rig.sidePanel()).front();
    return tooltipAt(rig.editor, *viewport.getViewedComponent(), place);
}
constexpr juce::Point<int> kTitleOfPanel{60, 14};
constexpr juce::Point<int> kNumberOfPanel{10, 14};

} // namespace

TEST_CASE("The prompt of a track shows in the tooltip at the title") { // F14, U2, U4
    Rig rig;
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1180, 756), std::pair(1600, 1024));
    CAPTURE(width);
    rig.editor.setSize(width, height);
    const juce::String prompt(rig.track().prompt);
    REQUIRE(prompt.isNotEmpty());
    CHECK(tooltipAtTitle(rig) == prompt);
    CHECK(tooltipAtState(rig).isEmpty());
    CHECK(tooltipInPanel(rig, kTitleOfPanel) == prompt);
    CHECK(tooltipInPanel(rig, kNumberOfPanel).isEmpty());

    rig.typePrompt({});
    CHECK(tooltipAtTitle(rig).isEmpty());
    CHECK(tooltipInPanel(rig, kTitleOfPanel).isEmpty());
}

TEST_CASE("The tooltip at the title has the prompt and then the message") { // F14, G7
    Rig rig;
    const juce::String prompt(rig.track().prompt);
    rig.startRepair();
    const auto message = tooltipAtState(rig);
    CHECK(message.contains("GrooveLM repairs the part while version 2 plays."));
    CHECK_FALSE(message.contains(prompt));
    CHECK(tooltipAtTitle(rig) == prompt + "\n\n" + message);
    CHECK(tooltipInPanel(rig, kTitleOfPanel) == prompt + "\n\n" + message);

    // Without a prompt, the message stays.
    rig.processor->editSession([id = rig.track().id](SessionController& c) { c.setPrompt(id, ""); });
    rig.update();
    CHECK(tooltipAtTitle(rig) == message);
}

TEST_CASE("A long prompt is cut in the tooltip") { // F14
    TrackView view;
    const auto length = GENERATE(599, 600, 601, 2000);
    const auto letter = GENERATE(0x57, 0xe9, 0x6f22, 0x1f3b9); // one to four bytes in UTF-8
    CAPTURE(length, letter);
    view.prompt = juce::String::repeatedString(
        juce::String::charToString(static_cast<juce::juce_wchar>(letter)), length);
    const auto tooltip = titleTooltip(view);
    CHECK(tooltip.length() == juce::jmin(length, 601));
    const bool isCut = length > 600;
    CHECK((tooltip == view.prompt) == !isCut);
    CHECK(tooltip.endsWith(juce::String::charToString(0x2026)) == isCut);
    CHECK(tooltip.substring(0, 599) == view.prompt.substring(0, 599));
    const auto bytes = tooltip.toStdString();
    CHECK(juce::CharPointer_UTF8::isValidString(bytes.data(), static_cast<int>(bytes.size())));
    // The smallest window has space for the complete tooltip.
    OctetLookAndFeel look;
    const auto area = look.getTooltipBounds(tooltip, {}, {0, 0, 10000, 10000});
    CHECK(area.getWidth() < 800);
    CHECK(area.getHeight() < 512);
}

TEST_CASE("The tooltip has no line breaks of the prompt, so many lines fit on the screen") { // F14
    TrackView view;
    view.prompt = "warm pad\n\n  slow attack \r\nno drums\n";
    view.message = "Ready.";
    CHECK(titleTooltip(view) == "warm pad slow attack no drums\n\nReady.");
    view.prompt = "\n \n";
    CHECK(titleTooltip(view) == "Ready.");

    view.prompt = juce::String::repeatedString("a\n", 1000);
    const auto tooltip = titleTooltip(view);
    CHECK(tooltip.startsWith("a a a "));
    OctetLookAndFeel look;
    CHECK(look.getTooltipBounds(tooltip, {}, {0, 0, 10000, 10000}).getHeight() < 512);
}

TEST_CASE("The description of a pad starts with the prompt") { // F14, U6
    Rig rig;
    const juce::String prompt(rig.track().prompt);
    const auto description = [&] { return rig.pad().createAccessibilityHandler()->getDescription(); };
    CHECK(description().startsWith("Prompt: " + prompt + "\nReturn selects the track."));
    rig.typePrompt({});
    CHECK(description().startsWith("Return selects the track."));
}

TEST_CASE("A new prompt does not need a new picture of the pads") { // F14
    Rig rig;
    FakeWindow window(rig.editor);
    rig.typePrompt("a first text");
    window.repainted.clear();
    rig.typePrompt("a second text");
    CHECK(rig.pad().getDescription().startsWith("Prompt: a second text\n"));
    CHECK_FALSE(window.repainted.isEmpty()); // the prompt field
    CHECK_FALSE(window.repainted.intersectsRectangle(
        window.getLocalArea(&rig.pad(), rig.pad().getLocalBounds())));
}

TEST_CASE("The buttons of a pad do not overlap at each window size") { // U2, U8
    Rig rig;
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1600, 1024));
    rig.editor.setSize(width, height);
    auto& pad = rig.pad();
    std::vector<juce::Component*> parts;
    for (auto* child : pad.getChildren())
        if (child->isVisible())
            parts.push_back(child);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        CHECK(pad.getLocalBounds().contains(parts[i]->getBounds()));
        CHECK(parts[i]->getWidth() >= 14);
        for (std::size_t j = i + 1; j < parts.size(); ++j)
            CHECK_FALSE(parts[i]->getBounds().intersects(parts[j]->getBounds()));
    }
}

// --- header ---

TEST_CASE("The header shows each state of the model in less than two seconds") { // U1, U6, M8
    Rig rig;
    const std::pair<ConnectionState, const char*> states[] = {
        {ConnectionState::notConnected, "Model: not connected"},
        {ConnectionState::notSignedIn, "Model: sign-in needed"},
        {ConnectionState::rateLimited, "Model: rate limited"},
        {ConnectionState::error, "Model: error"},
        {ConnectionState::connected, "Model: connected"}};
    rig.editor.setSize(800, 512);
    for (const auto& [state, text] : states) {
        CAPTURE(text);
        rig.model.setStatus({state, state == ConnectionState::connected ? "" : "Do this."});
        const double start = CFAbsoluteTimeGetCurrent();
        REQUIRE(runUntil([&] { return findButton(rig.header(), text) != nullptr; }));
        CHECK(CFAbsoluteTimeGetCurrent() - start < 2.0);
        auto& button = *findButton(rig.header(), text);
        CHECK(chipWidth(text) <= button.getWidth());
        CHECK(button.getTooltip().contains("Fake provider, Fake Model."));
        CHECK(button.getTooltip().contains("Do this.") == (state != ConnectionState::connected));
    }
    rig.fake.connection->chooseRoute(Route::none);
    rig.update();
    click(rig.header(), "Model: not connected");
    CHECK(rig.setup().isVisible());
}

// --- versions ---

TEST_CASE("Long names of models do not change the layout of the version list and the header") { // M6, U8
    Rig rig;
    const std::string longName =
        "company-with-a-long-name/model-with-a-very-long-name-3.5-405b-instruct:free";
    rig.model.setModels({{longName, longName, false}, {"other", "Other"}});
    rig.model.answer(rig.part(), longName);
    click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.waitForPad("generated v2"));
    rig.editor.setSize(800, 512);
    auto& list = *findAll<VersionList>(rig.editor).front();
    for (auto* row : list.getChildren())
        CHECK(list.getLocalBounds().contains(row->getBounds()));
    CHECK(rig.versionRow("Version 2, generated, plays now")->getTooltip().contains(juce::String(longName)));
    const auto text = [&] { return findButton(rig.header(), "Model: connected")->getTooltip(); };
    CHECK(runUntil([&] { return text().contains(juce::String(longName)); }));
    CHECK(text().contains(kNotTestedText));
    const auto tip = rig.editor.getLookAndFeel().getTooltipBounds(text(), {790, 5}, {0, 0, 800, 512});
    CHECK(tip.getWidth() <= 420);
}

TEST_CASE("The version list shows the provider and the model of generated and repaired versions") { // M6, G6
    Rig rig;
    rig.model.answer(rig.part(), "model-7");
    click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.waitForPad("generated v2"));
    rig.model.answer("This is not a track.");
    rig.model.answer(rig.part(), "model-8");
    click(rig.sidePanel(), "Adapt");
    REQUIRE(rig.waitForPad("repaired v3"));

    auto& list = *findAll<VersionList>(rig.editor).front();
    const auto tooltipOf = [&](const juce::String& name) {
        auto* row = findButton(list, name);
        return row != nullptr ? row->getTooltip() : juce::String();
    };
    CHECK(tooltipOf("Version 3, repaired, plays now").startsWith("Fake provider model-8. "));
    CHECK(tooltipOf("Version 2, generated").startsWith("Fake provider model-7. "));
    CHECK_FALSE(tooltipOf("Version 1, example").contains("Fake provider"));
}
