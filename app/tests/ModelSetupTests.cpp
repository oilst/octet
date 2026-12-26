// The model screen (requirements U9, M4 to M6, M8, Q8, G12), with a fake connection.
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include "ui/RouteText.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;
using Route = ModelConnection::Route;

namespace {

constexpr const char* kClaude = "Claude API";
constexpr const char* kRouter = "OpenRouter";
constexpr const char* kAgent = "Antigravity";
constexpr const char* kNone = "Work without a model";
const juce::KeyPress kEscape(juce::KeyPress::escapeKey);

juce::TextEditor& keyField(juce::Component& setup) {
    return *findAll<juce::TextEditor>(setup).front();
}

/// All texts that the screen shows.
juce::String shownText(juce::Component& setup) {
    juce::StringArray texts;
    for (auto* block : findAll<TextBlock>(setup))
        if (isVisibleIn(setup, *block) && block->getHeight() > 0)
            texts.add(block->getTitle());
    for (auto* chip : findAll<Chip>(setup))
        texts.add(chip->getTitle());
    return texts.joinIntoString("\n");
}

bool waitForText(juce::Component& setup, const juce::String& text) {
    return runUntil([&] { return shownText(setup).contains(text); });
}

bool isSelected(juce::Component& setup, const juce::String& route) {
    auto* card = findButton(setup, route);
    return card != nullptr && card->getToggleState();
}

/// No control covers a different one, and each one is inside its parent.
void checkChildren(juce::Component& parent) {
    std::vector<juce::Component*> parts;
    for (auto* child : parent.getChildren())
        if (child->isVisible() && !child->getBounds().isEmpty())
            parts.push_back(child);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        CAPTURE(parts[i]->getTitle());
        CHECK(parent.getLocalBounds().contains(parts[i]->getBounds()));
        for (std::size_t j = i + 1; j < parts.size(); ++j)
            CHECK_FALSE(parts[i]->getBounds().intersects(parts[j]->getBounds()));
    }
}

RouteDetails& detailsOf(juce::Component& setup) {
    return *findAll<RouteDetails>(setup).front();
}

/// No text is cut. The details can be higher than their place, because they scroll.
void checkLayout(juce::Component& setup) {
    checkChildren(setup);
    checkChildren(detailsOf(setup));
    for (auto* block : findAll<TextBlock>(setup)) {
        CAPTURE(block->getTitle());
        CHECK((!isVisibleIn(setup, *block) || block->getHeight() >= block->heightFor(block->getWidth())));
    }
}

bool mustScroll(juce::Component& setup) {
    auto& viewport = *findAll<juce::Viewport>(setup).front();
    return detailsOf(setup).getHeight() > viewport.getHeight();
}

struct Api {
    const char* card;
    Route route;
    const char* mainButton;
    std::string goodKey;
    FakeKeyStore& keys;
    FakeKeyStore& otherKeys;
};
Api pickApi(FakeConnection& fake) {
    if (GENERATE(true, false))
        return {kClaude,           Route::claudeApi, "Use the Claude API",
                FakeApi::kGoodKey, *fake.keys,       *fake.routerKeys};
    return {kRouter, Route::openRouter, "Use OpenRouter", FakeRouter::kGoodKey, *fake.routerKeys, *fake.keys};
}

/// The names of the rows, as a screen reader gets them.
juce::StringArray rowsOf(juce::ListBox& list) {
    juce::StringArray names;
    for (int row = 0; row < list.getListBoxModel()->getNumRows(); ++row)
        names.add(list.getListBoxModel()->getNameForRow(row));
    return names;
}

std::vector<ModelChoice> manyModels(int notTested) {
    std::vector<ModelChoice> models{{"a/one", "One"}, {"a/two", "Two"}};
    for (int i = 0; i < notTested; ++i)
        models.push_back({"b/model-" + std::to_string(i), "Model " + std::to_string(i), false});
    return models;
}

} // namespace

TEST_CASE("The first run recommends the Claude API, and only the main button makes it active") {
    FakeConnection fake(false); // M4, Q8, U9
    const bool isInstalled = GENERATE(true, false);
    *fake.isAgentInstalled = isInstalled;
    fake.connection->checkNow();
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    REQUIRE(setup.isVisible());
    CHECK(shownText(setup).contains("asks an AI model"));
    CHECK(isSelected(setup, kClaude));
    CHECK(findButton(setup, "Claude API, recommended") != nullptr);
    CHECK(findButton(setup, "Antigravity, experimental") != nullptr);

    click(setup, kNone);
    click(setup, kAgent);
    CHECK(shownText(setup).contains(isInstalled ? "found on this computer" : "Install Antigravity"));
    CHECK(shownText(setup).contains("Open the GrooveLM app by hand"));
    CHECK_FALSE(fake.connection->view().isSetUp);
    CHECK(shownText(setup).contains("State: not active"));
    click(setup, "Use Antigravity");
    CHECK(fake.connection->view().route == Route::agent);
    CHECK(findButton(setup, "Antigravity, experimental, active") != nullptr);
    CHECK(waitForText(setup, "State: connected"));
    CHECK_FALSE(shownText(setup).contains("asks an AI model"));
    click(setup, "Done");
    CHECK_FALSE(setup.isVisible());
}

TEST_CASE("The screen tells which data goes to whom before the user selects a route") { // Q8
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    for (const char* route : {kClaude, kRouter, kAgent, kNone}) {
        CAPTURE(route);
        click(setup, route);
        const auto text = shownText(setup);
        CHECK(
            text.contains("GrooveLM sends your prompts, the code, the knobs and the notes of the tracks, and "
                          "facts about the session (tempo, scale, other tracks) to the provider that you "
                          "select. If you add an audio file, GrooveLM sends measured values of it, for "
                          "example the key, the tempo and the notes. It sends the audio only after you "
                          "permit it, and only to a model that accepts audio. GrooveLM never sends other "
                          "audio or the name of the file."));
        CHECK(text.contains("With the Claude API and with OpenRouter, a small Claude model (Haiku 5.5) reads "
                            "each new prompt first and replaces the names of artists and songs, also if you "
                            "select a different model."));
        // The setting data_collection "deny" of OpenRouter does not exclude that a company keeps the text.
        CHECK(text.contains("OpenRouter sends the text, and the audio if you permit it, to a company that "
                            "offers the model. GrooveLM permits only companies that, as far as OpenRouter "
                            "knows, do not store the data to train models. A company can still keep the "
                            "data") == (route == kRouter));
        CHECK(text.contains("Antigravity sends the text, and the audio if you permit it, to its provider "
                            "with your account. It can keep a copy on this computer.") == (route == kAgent));
    }
}

TEST_CASE("Escape on the first run means not now") { // U9
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    if (GENERATE(true, false))
        CHECK(pressKey(*findButton(host.setup(), kAgent), kEscape));
    else
        click(host.setup(), "Not now");
    CHECK_FALSE(host.setup().isVisible());
    CHECK_FALSE(fake.connection->view().isSetUp);
    CHECK(findButton(host.sidePanel(), "Connect a model") != nullptr);
    host.closeEditor();
    CHECK(findAll<ModelSetup>(host.openEditor()).front()->isVisible());
}

TEST_CASE("The first run leaves the keyboard to a DAW, and the standalone app can use it") { // U6, U9
    FakeConnection fake(false);
    const bool isStandalone = GENERATE(true, false);
    Host host(isStandalone ? juce::AudioProcessor::wrapperType_Standalone
                           : juce::AudioProcessor::wrapperType_AudioUnit,
              fake.connection);
    auto& editor = host.openEditor();
    auto& setup = *findAll<ModelSetup>(editor).front();
    REQUIRE(setup.isVisible());
    // Without a window, no component can get the focus. So the screen waits for it, or it does not want it.
    CHECK(setup.isWaitingForFocus() == isStandalone);
    // A click gives the focus to a part of the screen, because each parent of it accepts the click.
    CHECK(setup.getComponentAt(setup.getLocalBounds().getCentre()) != nullptr);

    click(setup, "Not now");
    CHECK_FALSE(setup.isWaitingForFocus());
    click(editor, "Model: not connected"); // the user opens the screen
    REQUIRE(setup.isVisible());
    CHECK(setup.isWaitingForFocus());
}

TEST_CASE("Work without a model ends the first run") { // G12
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    click(host.setup(), kNone);
    CHECK(shownText(host.setup()).contains("saved sessions still play"));
    for (auto* button : findAll<juce::TextButton>(host.setup())) // the route has the same text
        if (button->getButtonText() == kNone)
            button->onClick();
    host.update();
    CHECK_FALSE(host.setup().isVisible());
    CHECK(fake.connection->view().isSetUp);
    host.closeEditor();
    CHECK_FALSE(findAll<ModelSetup>(host.openEditor()).front()->isVisible());
}

// --- the key ---

TEST_CASE("The key goes to the key store of its route, and the field is empty at once") { // M5
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    const auto api = pickApi(fake);
    const juce::String goodKey(api.goodKey);
    click(setup, api.card);
    CHECK(shownText(setup).contains("keychain of macOS"));
    CHECK(keyField(setup).getPasswordCharacter() != 0);
    keyField(setup).setText(goodKey);
    const int way = GENERATE(0, 1, 2);
    if (way == 0)
        findButton(setup, "Save key")->onClick();
    else if (way == 1)
        CHECK(pressKey(keyField(setup), juce::KeyPress(juce::KeyPress::returnKey)));
    else
        findButton(setup, api.mainButton)->onClick(); // a typed key must not get lost
    if (way == 1)
        runMessages(0.05);
    CHECK(keyField(setup).isEmpty());
    CHECK_FALSE(keyField(setup).undo());
    CHECK(keyField(setup).isEmpty());
    CHECK(waitForText(setup, "The key is in the keychain."));
    CHECK(api.keys.key() == api.goodKey);
    CHECK(api.otherKeys.key().empty());
    CHECK_FALSE(shownText(setup).contains(goodKey));

    if (way != 2)
        click(setup, api.mainButton);
    CHECK(waitForText(setup, "State: connected"));
    CHECK(findButton(host.header(), "Model: connected") != nullptr);

    click(setup, "Remove key");
    CHECK(waitForText(setup, "There is no key in the keychain."));
    CHECK(api.keys.key().empty());
    CHECK(waitForText(setup, "State: not connected"));
}

TEST_CASE("A key that the user typed for one service never goes to a different one") { // M5
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    keyField(setup).setText(FakeApi::kGoodKey);
    click(setup, kRouter);
    CHECK(keyField(setup).isEmpty());
    click(setup, "Use OpenRouter");
    CHECK(waitForText(setup, "There is no key in the keychain."));
    CHECK(fake.routerKeys->key().empty());
    CHECK(fake.keys->key().empty());
}

TEST_CASE("Undo does not bring a key back after the route changes, also from an empty field") { // M5
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    auto& field = keyField(setup);
    const juce::KeyPress undo('z', juce::ModifierKeys::commandModifier, 0);
    field.insertTextAtCaret(FakeApi::kGoodKey);
    field.selectAll();
    field.insertTextAtCaret({}); // the user deletes the text
    REQUIRE(field.isEmpty());
    click(setup, kRouter);
    field.keyPressed(undo);
    CHECK(field.isEmpty());
    CHECK_FALSE(field.undo());
}

TEST_CASE("The screen shows a problem with the key only on its route") { // M5
    FakeConnection fake(false);
    fake.routerKeys->setProblem("The fake keychain is locked.");
    OpenEditor host(fake.connection);
    click(host.setup(), kRouter);
    keyField(host.setup()).setText("a-key");
    click(host.setup(), "Save key");
    CHECK(waitForText(host.setup(), "Error. The fake keychain is locked."));
    click(host.setup(), kClaude);
    CHECK_FALSE(shownText(host.setup()).contains("is locked"));
}

TEST_CASE("While the keychain works, the screen tells that macOS can ask") { // M5
    FakeConnection fake(false);
    ModelSetup setup(*fake.connection);
    setup.setSize(800, 512);
    auto view = fake.connection->view();
    view.isSetUp = true;
    view.route = GENERATE(Route::claudeApi, Route::openRouter);
    view.keys[view.route].isBusy = true;
    setup.setView(view, 0);
    CHECK(shownText(setup).contains("macOS can ask for your permission"));
}

TEST_CASE("Text in the key field is gone after the screen closes") { // M5
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    click(host.setup(), kClaude);
    keyField(host.setup()).setText("a-key");
    pressKey(keyField(host.setup()), kEscape);
    host.update();
    CHECK_FALSE(host.setup().isVisible());
    CHECK(keyField(host.setup()).isEmpty());
    CHECK(fake.keys->key().empty());
}

// --- models and state ---

TEST_CASE("The user selects a model of the active provider") { // M6
    FakeConnection fake;
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    click(host.header(), "Model: connected");
    const auto modelButton = [&](const juce::String& name) {
        return findButton(setup, "Model for the next generations: " + name);
    };
    CHECK(modelButton("Fake Model") == nullptr); // the provider has one model only
    fake.agent->setModels({{"", "Default"}, {"big", "Big"}, {"small", "Small"}});
    REQUIRE(runUntil([&] { return modelButton("Default") != nullptr; }));
    click(setup, "Default");
    auto& list = *findAll<juce::ListBox>(setup).front();
    CHECK(rowsOf(list) == juce::StringArray{"Default, selected", "Big", "Small"});
    CHECK(findButton(setup, "Show all") == nullptr); // each model is tested
    CHECK_FALSE(shownText(setup).contains(kNotTestedText));
    CHECK(pressKey(list, juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fake.connection->view().model.empty()); // the keys only move the selection
    CHECK(pressKey(list, juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(fake.connection->view().model == "big");
    CHECK(modelButton("Big") != nullptr);
    CHECK_FALSE(isVisibleIn(setup, list));

    fake.agent->setModels({{"", "Default"}, {"small", "Small"}}); // the choice stays (M6)
    REQUIRE(runUntil([&] { return modelButton("big") != nullptr; }));
    CHECK(shownText(setup).contains("not in the list of the provider at this time"));
    click(setup, "big");
    CHECK(rowsOf(list) ==
          juce::StringArray{"Default", "Small", "big, selected, Not in the list of the provider"});

    click(setup, kClaude); // not active
    CHECK_FALSE(isVisibleIn(setup, list));
    CHECK(modelButton("big") == nullptr);
}

TEST_CASE("The list has the tested models first, and the others only if the user asks for them") { // M6
    const std::vector<ModelChoice> models{
        {"x/zeta", "Zeta", false}, {"a/one", "One"}, {"y/alpha", "alpha", false}, {"a/two", "Two"}};
    const auto namesOf = [&](const std::string& selected, const ModelFilter& filter) {
        juce::StringArray names;
        for (const auto& choice : filterModels(models, selected, filter))
            names.add(choice.name);
        return names;
    };
    CHECK(namesOf("a/one", {}) == juce::StringArray{"One", "Two"});
    CHECK(namesOf("x/zeta", {}) == juce::StringArray{"One", "Two", "Zeta"}); // the user sees the choice
    CHECK(namesOf("a/one", {true, ""}) == juce::StringArray{"One", "Two", "alpha", "Zeta"});
    CHECK(namesOf("a/one", {true, "ALPHA"}) == juce::StringArray{"alpha"});
    CHECK(namesOf("a/one", {true, " y/ alp "}) == juce::StringArray{"alpha"}); // the words, also of the id
    CHECK(namesOf("a/one", {false, "alpha"}).isEmpty());
}

TEST_CASE("The text about the agent tool tells which program must be open") { // M2
    FakeConnection fake;
    const bool startsAgentTool = GENERATE(false, true);
    fake.parts.startsAgentTool = startsAgentTool;
    OpenEditor host(std::make_shared<ModelConnection>(fake.parts));
    click(host.header(), "Model: connected");
    CHECK(shownText(host.setup()).contains("Open the GrooveLM app by hand") != startsAgentTool);
    CHECK(shownText(host.setup()).contains("GrooveLM in a DAW can also use the tool") == startsAgentTool);
}

TEST_CASE("No text about a route names a different app") { // F11
    juce::StringArray texts{kOwnAgentDetails, kPrivacyText};
    for (const RouteText& text : kRouteTexts)
        texts.addArray({text.title, text.label, text.summary, text.details, text.privacy, text.mainButton});
    for (const auto& text : texts) {
        CAPTURE(text);
        CHECK_FALSE(text.contains("ompanion"));
    }
}

TEST_CASE("The models of the short list need no Show all, and they come after the tested ones") { // M6
    const std::vector<ModelChoice> models{{"x/alpha", "Alpha", false},
                                          {"google/gemini-b", "Gemini B", false, true},
                                          {"a/one", "One"},
                                          {"google/gemini-a", "Gemini A", false, true}};
    const auto namesOf = [&](const ModelFilter& filter) {
        juce::StringArray names;
        for (const auto& choice : filterModels(models, "a/one", filter))
            names.add(choice.name);
        return names;
    };
    CHECK(namesOf({}) == juce::StringArray{"One", "Gemini A", "Gemini B"});
    CHECK(namesOf({false, "gemini"}) == juce::StringArray{"Gemini A", "Gemini B"});
    CHECK(namesOf({true, ""}) == juce::StringArray{"One", "Gemini A", "Gemini B", "Alpha"});
}

TEST_CASE("The list of OpenRouter with 400 models has a filter and marks the models without a test") { // M6
    FakeConnection fake(false);
    fake.connection->chooseRoute(Route::openRouter);
    fake.routerKeys->write(FakeRouter::kGoodKey);
    fake.router->setModels(manyModels(400));
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    REQUIRE(runUntil([&] { return findButton(host.header(), "Model: connected") != nullptr; }));
    click(host.header(), "Model: connected");
    click(setup, "One");
    auto& picker = *findAll<ModelPicker>(setup).front();
    auto& list = *findAll<juce::ListBox>(picker).front();
    CHECK(rowsOf(list) == juce::StringArray{"One, selected", "Two"});
    CHECK(
        shownText(setup).contains("Not tested with GrooveLM: 400 more models. Click Show all to see them."));

    const double start = CFAbsoluteTimeGetCurrent();
    findButton(picker, "Show all")->triggerClick();
    REQUIRE(runUntil([&] { return rowsOf(list).size() == 402; }));
    CHECK(CFAbsoluteTimeGetCurrent() - start < 0.5);
    CHECK(rowsOf(list)[2] == "Model 0, Not tested with GrooveLM");
    CHECK(shownText(setup).contains("Not tested with GrooveLM: nobody measured the tracks"));
    CHECK(list.getViewport()->getViewedComponent()->getNumChildComponents() < 60); // only the visible rows

    auto& filter = *findAll<juce::TextEditor>(picker).front();
    filter.setText("model-39");
    host.update();
    CHECK(rowsOf(list).size() == 11);
    CHECK(pressKey(filter, juce::KeyPress(juce::KeyPress::downKey))); // the arrow keys move in the list
    CHECK(pressKey(filter, juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(fake.connection->view().model == "b/model-390");
    CHECK_FALSE(picker.isVisible());
    CHECK(shownText(setup).contains("Not tested with GrooveLM. A track can be bad"));
    CHECK(runUntil([&] {
        return findButton(host.header(), "Model: connected")
            ->getTooltip()
            .contains("OpenRouter, Model 390. Not tested with GrooveLM.");
    }));

    click(setup, "Model 390");
    CHECK(filter.isEmpty());
    findButton(picker, "Show all")->triggerClick(); // off again: the selected model stays in the list
    REQUIRE(runUntil([&] { return rowsOf(list).size() == 3; }));
    CHECK(rowsOf(list)[2] == "Model 390, selected, Not tested with GrooveLM");
    filter.setText("no such model");
    host.update();
    CHECK(shownText(setup).contains("Click Show all to look at all models"));
}

TEST_CASE("Escape and Back close the model list, and the model screen stays open") { // U6
    FakeConnection fake;
    fake.agent->setModels(manyModels(3));
    OpenEditor host(fake.connection);
    click(host.header(), "Model: connected");
    click(host.setup(), "One");
    auto& picker = *findAll<ModelPicker>(host.setup()).front();
    REQUIRE(picker.isVisible());
    const int way = GENERATE(0, 1, 2);
    if (way == 0)
        CHECK(pressKey(*findAll<juce::ListBox>(picker).front(), kEscape));
    else if (way == 1)
        pressKey(*findAll<juce::TextEditor>(picker).front(), kEscape);
    else
        click(picker, "Back");
    host.update();
    CHECK_FALSE(picker.isVisible());
    CHECK(host.setup().isVisible());
    CHECK(findButton(host.setup(), "One") != nullptr);
    CHECK(fake.connection->view().model == "a/one"); // no change
}

TEST_CASE("Check again looks for the agent tool and the state, and the user sees it") { // M8
    FakeConnection fake(false);
    *fake.isAgentInstalled = false;
    fake.connection->checkNow();
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    click(setup, kAgent);
    REQUIRE(shownText(setup).contains("Install Antigravity"));
    *fake.isAgentInstalled = true;
    click(setup, "Check again");
    CHECK(findButton(setup, "Checking...") != nullptr); // also if the check is fast
    CHECK(waitForText(setup, "found on this computer"));
    CHECK(runUntil([&] { return findButton(setup, "Check again") != nullptr; }));

    click(setup, "Use Antigravity");
    REQUIRE(waitForText(setup, "State: connected"));
    click(setup, "Check again");
    CHECK(shownText(setup).contains("State: checking"));
    CHECK(waitForText(setup, "State: connected"));
}

// --- keyboard and layout ---

TEST_CASE("The focus stays on the model screen and goes from the routes to the main button") { // U6
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    auto& setup = host.setup();
    click(setup, kClaude);
    REQUIRE(setup.isKeyboardFocusContainer());
    const auto all = setup.createKeyboardFocusTraverser()->getAllComponents(&setup);
    juce::StringArray names;
    for (auto* component : all) {
        CHECK(setup.isParentOf(component));
        // The accessible name of a button without a title is its text.
        const auto* button = dynamic_cast<juce::Button*>(component);
        const bool usesText = button != nullptr && component->getTitle().isEmpty();
        names.add(usesText ? button->getButtonText() : component->getTitle());
    }
    CHECK(names.joinIntoString("|") ==
          juce::StringArray({"Claude API, recommended", kRouter, "Antigravity, experimental", kNone,
                             "API key for Claude API", "Save key", "Remove key", "Check again", "Not now",
                             "Use the Claude API"})
              .joinIntoString("|"));
    auto& sequencer = *findAll<StepSequencer>(host.editor).front();
    CHECK_FALSE(host.sidePanel().isAccessible());
    CHECK_FALSE(sequencer.isAccessible());
    click(setup, "Not now");
    CHECK(host.sidePanel().isAccessible());
    CHECK(sequencer.isAccessible());
}

TEST_CASE("A click on a different route while the model list is open leaves the focus on the route") { // U6
    FakeConnection fake;
    fake.agent->setModels(manyModels(3));
    OpenEditor host(fake.connection);
    FakeWindow window(host.editor);
    click(host.header(), "Model: connected");
    click(host.setup(), "One");
    auto& picker = *findAll<ModelPicker>(host.setup()).front();
    REQUIRE(picker.hasKeyboardFocus(true));
    auto& card = *findButton(host.setup(), kClaude);
    window.clickWithMouse(card);
    CHECK_FALSE(picker.isVisible());
    CHECK(isSelected(host.setup(), kClaude));
    CHECK(card.hasKeyboardFocus(false));
}

TEST_CASE("After Back, the focus is on the button that opened the model list") { // U6
    FakeConnection fake;
    fake.agent->setModels(manyModels(3));
    OpenEditor host(fake.connection);
    FakeWindow window(host.editor);
    click(host.header(), "Model: connected");
    click(host.setup(), "One");
    window.clickWithMouse(*findButton(*findAll<ModelPicker>(host.setup()).front(), "Back"));
    CHECK(findButton(host.setup(), "One")->hasKeyboardFocus(false));
}

TEST_CASE("The Tab key never goes behind the model screen on the first run in a DAW") { // U6, U9
    FakeConnection fake(false);
    OpenEditor host(fake.connection);
    FakeWindow window(host.editor);
    window.activate();
    REQUIRE(host.editor.hasKeyboardFocus(false)); // the DAW gives the focus to the editor
    const auto shift = GENERATE(juce::ModifierKeys::noModifiers, juce::ModifierKeys::shiftModifier);
    for (int i = 0; i < 12; ++i) {
        window.press(juce::KeyPress::tabKey, shift);
        CAPTURE(i);
        CHECK(host.setup().hasKeyboardFocus(true));
    }
    click(host.setup(), "Not now");
    window.press(juce::KeyPress::tabKey);
    CHECK(host.editor.hasKeyboardFocus(true)); // the content is back
    CHECK_FALSE(host.setup().hasKeyboardFocus(true));
}

TEST_CASE("The space key selects a route and does not start the transport") { // U6
    FakeConnection fake(false);
    Host host(juce::AudioProcessor::wrapperType_Standalone, fake.connection);
    auto& editor = host.openEditor();
    const juce::KeyPress space(juce::KeyPress::spaceKey);
    auto& setup = *findAll<ModelSetup>(editor).front();
    CHECK(pressKey(*findButton(setup, kNone), space));
    runMessages(0.1);
    CHECK(isSelected(setup, kNone));
    CHECK_FALSE(pressKey(*findButton(setup, "Check again"), space));
    CHECK_FALSE(host.processor->transport().isPlaying());
}

TEST_CASE("The model screen shows all texts in the smallest and in the largest window") { // U8, U9
    FakeConnection fake(false);
    ModelSetup setup(*fake.connection);
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1600, 1024));
    setup.setSize(width, height);
    setup.open(false);
    auto view = fake.connection->view();
    for (const char* route : {kClaude, kRouter, kAgent, kNone}) {
        CAPTURE(route);
        click(setup, route);
        checkLayout(setup);
        CHECK_FALSE(mustScroll(setup));
    }
    view.isSetUp = true;
    view.models = manyModels(5);
    view.models.push_back({"c/long", juce::String::repeatedString("Long name ", 12).toStdString(), false});
    for (const auto route : {Route::claudeApi, Route::openRouter, Route::agent, Route::none}) {
        CAPTURE(static_cast<int>(route));
        view.route = route;
        view.status = {ConnectionState::connected, {}};
        view.model = "a/one";
        setup.setView(view, 0);
        CHECK_FALSE(mustScroll(setup));
        // The longest texts: an error of the API can quote 200 characters, and so can the keychain.
        view.status = {ConnectionState::error, "The Claude API did not accept the request. Reason: " +
                                                   juce::String::repeatedString("reason ", 28).toStdString()};
        view.model = "c/long";
        for (auto& [api, key] : view.keys)
            key.problem = "The keychain has a problem (-25293). Reason: The user name or passphrase you "
                          "entered is not correct.";
        for (const bool isInstalled : {true, false}) {
            view.isAgentInstalled = isInstalled;
            setup.setView(view, 0);
            checkLayout(setup);
        }
        for (auto& [api, key] : view.keys)
            key.problem.clear();
        if (route == Route::none)
            continue;
        findButton(setup, "Model for the next generations: " + modelName(view))->onClick();
        auto& picker = *findAll<ModelPicker>(setup).front();
        REQUIRE(picker.isVisible());
        checkLayout(setup);
        CHECK(findAll<juce::ListBox>(picker).front()->getHeight() >= 100);
    }
}
