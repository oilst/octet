// The generation in the editor: Generate, the phases, the prompt, the pads, the header and the version list
// (requirements G1, G2, G6, G10, G11, U1, U2, U4, U6, M6, M8). The model is a fake.
#include "EditorTestSupport.h"
#include "octet/core/PartJson.h"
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
    std::string part() const { return writePart(track().current()->part, ""); }
    /// The same part, but knob 4 does nothing (K7).
    std::string partWithSilentKnob() const {
        auto part = track().current()->part;
        for (auto& section : part.code)
            section.text = juce::String(section.text).replace("kK4", "0.3").toStdString();
        return writePart(part, "");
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
    CHECK(findButton(rig.sidePanel(), "Generate again") != nullptr);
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
    CHECK(rig.panelShows("does not change the sound. Octet repairs the part while version 2 plays."));
    CHECK(rig.pad().getTooltip().contains("Octet repairs the part while version 2 plays."));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);
    CHECK(findButton(rig.header(), "Model: working") != nullptr);

    if (GENERATE(true, false)) {
        rig.model.answer(rig.part()); // not better: the same silent knob
        CHECK(rig.waitForPad("generated v2"));
        CHECK(rig.panelShows("is not better"));
        CHECK(rig.track().versions.size() == 2);
    } else {
        rig.model.answer(writePart(rig.track().versions[0].part, ""));
        CHECK(rig.waitForPad("repaired v3"));
        CHECK(rig.versionRow("Version 3, repaired, plays now") != nullptr);
        CHECK_FALSE(rig.panelShows("does not change the sound"));
    }
    CHECK(findButton(rig.sidePanel(), "Generate again") != nullptr);
}

TEST_CASE("After a change of the user, the repaired part goes only into the list") { // K7, G9
    Rig rig;
    rig.startRepair();
    const int way = GENERATE(0, 1, 2);
    if (way == 0) {
        click(rig.sidePanel(), "Version 1, example");
        CHECK(runUntil([&] { return rig.track().currentVersion == 0; }));
        CHECK(rig.padShows("repairing"));
        CHECK(rig.panelShows("Octet repairs version 2."));
    } else if (way == 1) {
        auto& knob = *findAll<KnobControl>(rig.sidePanel()).front();
        REQUIRE(knob.isEnabled());
        knob.onChange(0.9);
    } else {
        rig.processor->editSession([&](SessionController& c) { c.toggleStep(rig.track().id, 0); });
    }
    const int current = rig.track().currentVersion;
    rig.model.answer(writePart(rig.track().versions[0].part, ""));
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
    rig.model.answer(rig.part());
    click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.waitForPad("generated v2"));
    click(rig.sidePanel(), "Generate again");
    REQUIRE(rig.waitForPad("writing"));

    click(rig.sidePanel(), "Version 1, example");
    REQUIRE(runUntil([&] { return rig.track().currentVersion == 0; }));
    CHECK(rig.padShows("writing"));
    CHECK(rig.versionRow("Version 1, example, plays now") != nullptr);

    for (const char* name : {"Paste track", "Copy track", "Examples"}) {
        CAPTURE(name);
        auto* button = findButton(rig.sidePanel(), name);
        REQUIRE(button != nullptr);
        CHECK(button->isEnabled());
    }
    for (auto* knob : findAll<KnobControl>(rig.sidePanel()))
        CHECK(knob->isEnabled());

    const auto id = rig.track().id;
    if (GENERATE(true, false))
        rig.processor->editSession([&](SessionController& c) { c.loadExample(id, 1); });
    else
        rig.processor->editSession([&](SessionController& c) { c.importPart(id, rig.part()); });
    REQUIRE(runUntil([&] { return rig.track().versions.size() == 3; }));
    CHECK(runUntil([&] { return rig.padShows("writing"); }));
    CHECK(findButton(rig.sidePanel(), "Cancel") != nullptr);

    rig.model.answer(writePart(rig.track().versions[0].part, "")); // the new version plays when it is ready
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
    click(rig.sidePanel(), "Generate again"); // it waits during the next steps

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
    CHECK(rig.panelShows("Octet replaced the names"));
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
    prompt.setPrompt(1, "like Somebody");
    field.setText("like Somebody, dark");
    prompt.setPrompt(1, "funk"); // before the message about the new text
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

// --- pads ---

TEST_CASE("The button on a pad generates this track and selects it") { // U2
    Rig rig;
    auto& pad = rig.pad(2);
    auto* button = findButton(pad, "Generate track 3 again");
    REQUIRE(button != nullptr);
    CHECK(dynamic_cast<juce::SettableTooltipClient&>(*button).getTooltip().isNotEmpty());
    click(pad, "Generate track 3 again");
    CHECK(pad.getTitle().endsWith("writing, selected"));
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
    click(rig.sidePanel(), "Generate again");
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
