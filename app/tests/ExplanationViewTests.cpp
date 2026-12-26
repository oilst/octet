// The registers "Explanation" and "Code" in the side panel (F12): each state, the buttons, Copy, the
// keyboard, and the names for a screen reader. The model is a fake.
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include "octet/core/PartJson.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;
using Kind = ExplanationParagraph::Kind;
using Route = ModelConnection::Route;

namespace {

constexpr const char* kAnswer = R"({"soundDesign":"A drum with a filter.","composition":"A firm rhythm."})";
constexpr const char* kExplain = "Explain sound design and composition";
constexpr const char* kCancel = "Cancel the explanation";
constexpr const char* kTryAgain = "Try again to explain sound design and composition";
const juce::String kModules = "Modules: none. The sound is written directly in Csound.";
const juce::String kProposal =
    "The model can explain how this sound is made and why the composition works.";
const juce::String kNoPlay = "GrooveLM cannot play this version, so the model cannot explain it.";
const juce::String kText = "Sound design\nA drum with a filter.\n\nComposition\nA firm rhythm.";

/// An open editor whose first track is ready. The test gives the answers of the model.
struct Rig : private FakeConnection, OpenEditor {
    Rig() : OpenEditor(FakeConnection::connection), fake(*this), model(*agent) {
        waitUntilIdle();
        update();
        connect(editor);
    }
    /// The tests replace the clipboard and the screen reader.
    void connect(juce::Component& root) {
        findAll<ExplanationSection>(root).front()->onCopy = [this](const auto& text) { copied = text; };
        dynamic_cast<PluginEditor&>(root).actions().onAnnounce = [this](const auto& text) {
            announced.add(text);
        };
    }

    ExplanationSection& section() { return *findAll<ExplanationSection>(editor).front(); }
    ReadOnlyText& text() { return *findAll<ReadOnlyText>(section()).front(); }
    juce::String shown() { return text().getText(); }
    int scrollPosition() { return findAll<juce::Viewport>(text()).front()->getViewPositionY(); }
    Track track() const { return session().tracks.front(); }
    void explain(const std::string& answer = kAnswer) {
        processor->explain(track().id);
        REQUIRE(runUntil([&] { return findButton(section(), kCancel) != nullptr; }));
        model.answer(answer);
        REQUIRE(runUntil([&] { return findButton(section(), kCancel) == nullptr; }));
    }
    void fail(const std::string& error) {
        processor->explain(track().id);
        REQUIRE(runUntil([&] { return findButton(section(), kCancel) != nullptr; }));
        model.answerError(error);
        REQUIRE(runUntil([&] { return findButton(section(), kTryAgain) != nullptr; }));
    }

    FakeConnection& fake;
    FakeProvider& model;
    juce::String copied;
    juce::StringArray announced;
};

ExplanationView explained() {
    ExplanationView view;
    view.hasPart = true;
    view.modules = "Modules: Plaits.";
    view.soundDesign = "A.";
    view.composition = "B.";
    view.action = ExplainAction::explainAgain;
    return view;
}

} // namespace

TEST_CASE("Each state of the explanation has its text (F12)") {
    ExplanationView view;
    CHECK(explanationParagraphs(view) ==
          std::vector<ExplanationParagraph>{{Kind::text, "This track has no sound yet."}});

    view.hasPart = true;
    const ExplanationParagraph noPlay{Kind::text, kNoPlay};
    CHECK(explanationParagraphs(view) == std::vector<ExplanationParagraph>{noPlay});

    view.modules = "Modules: Plaits.";
    const ExplanationParagraph modules{Kind::modules, view.modules};
    CHECK(explanationParagraphs(view) == std::vector<ExplanationParagraph>{modules, {Kind::text, kProposal}});

    view.isWorking = true;
    const juce::String work = "The model writes the explanation. The track continues to play.";
    CHECK(explanationParagraphs(view) == std::vector<ExplanationParagraph>{modules, {Kind::work, work}});
    view.otherVersion = 3;
    CHECK(explanationParagraphs(view).back().text ==
          "The model writes the explanation of version 3. The track continues to play.");

    view = explained();
    const std::vector<ExplanationParagraph> texts{{Kind::heading, "Sound design"},
                                                  {Kind::text, "A."},
                                                  {Kind::heading, "Composition"},
                                                  {Kind::text, "B."}};
    const auto with = [&](std::vector<ExplanationParagraph> start) {
        start.insert(start.end(), texts.begin(), texts.end());
        return start;
    };
    CHECK(explanationParagraphs(view) == with({modules}));
    view.isOutdated = true;
    const ExplanationParagraph mark{Kind::warning, "You changed the track after this explanation."};
    CHECK(explanationParagraphs(view) == with({modules, mark}));
    view.problem = "No answer.";
    CHECK(explanationParagraphs(view) == with({modules, {Kind::error, "Error. No answer."}, mark}));

    view = explained();
    view.soundDesign = view.composition = {};
    view.problem = "No answer.";
    CHECK(explanationParagraphs(view) ==
          std::vector<ExplanationParagraph>{modules, {Kind::error, "Error. No answer."}});

    view = explained();
    view.modules = {};
    CHECK(explanationParagraphs(view) == with({noPlay}));
}

TEST_CASE("A click asks the model, and the text comes into the side panel (F12)") {
    Rig rig;
    CHECK(rig.shown() == kModules + "\n\n" + kProposal);
    CHECK(rig.model.requests().empty()); // only after a click

    click(rig.section(), kExplain);
    REQUIRE(runUntil([&] { return findButton(rig.section(), kCancel) != nullptr; }));
    CHECK(rig.shown().contains("The model writes the explanation. The track continues to play."));
    CHECK(findButton(rig.section(), kExplain) == nullptr);
    CHECK(findButton(rig.header(), "Model: working") != nullptr);
    CHECK(findButton(rig.sidePanel(), "Generate again") != nullptr); // a generation can run also
    CHECK(rig.model.requests().size() == 1);
    CHECK(rig.model.lastRequest().model == "fake-model");
    const int changes = rig.log.projectChanges;

    rig.model.answer(kAnswer);
    REQUIRE(runUntil([&] { return findButton(rig.section(), "Explain again") != nullptr; }));
    CHECK(rig.shown() == kModules + "\n\n" + kText);
    CHECK(rig.announced == juce::StringArray("The explanation is ready."));
    CHECK(runUntil([&] { return rig.log.projectChanges > changes; })); // the host stores it
}

TEST_CASE("Cancel stops the explanation, and the host hears nothing (F12, H6)") {
    Rig rig;
    const int changes = rig.log.projectChanges;
    click(rig.section(), kExplain);
    REQUIRE(rig.model.waitForRequests(1));
    REQUIRE(runUntil([&] { return findButton(rig.section(), kCancel) != nullptr; }));
    click(rig.section(), kCancel);
    REQUIRE(runUntil([&] { return findButton(rig.section(), kExplain) != nullptr; }));
    CHECK(runUntil([&] { return rig.model.cancelledRequests() == 1; }));
    CHECK(rig.shown() == kModules + "\n\n" + kProposal);
    CHECK(rig.announced.isEmpty());
    CHECK(rig.log.projectChanges == changes);
}

TEST_CASE("A change by the user marks the explanation (F12)") {
    Rig rig;
    rig.explain();
    rig.processor->editSession([id = rig.track().id](auto& c) { c.toggleStep(id, 0); });
    rig.update();
    CHECK(rig.shown() == kModules + "\n\nYou changed the track after this explanation.\n\n" + kText);
    CHECK(findButton(rig.section(), "Explain again") != nullptr);
}

TEST_CASE("A failure shows its reason, and the old explanation stays below it (F12)") {
    Rig rig;
    rig.fail("The network is gone.");
    CHECK(rig.shown() == kModules + "\n\nError. The network is gone.");
    CHECK(rig.announced == juce::StringArray("Error. The network is gone."));
    CHECK(findButton(rig.section(), kTryAgain)->getButtonText() == "Try again");

    rig.model.answer(kAnswer);
    click(rig.section(), kTryAgain);
    REQUIRE(runUntil([&] { return rig.shown() == kModules + "\n\n" + kText; }));
    rig.fail("The network is gone again.");
    CHECK(rig.shown() == kModules + "\n\nError. The network is gone again.\n\n" + kText);
}

TEST_CASE("Without a model, the button opens the model settings (F12)") {
    Rig rig;
    rig.explain();
    rig.fake.connection->chooseRoute(Route::none);
    REQUIRE(runUntil([&] { return findButton(rig.section(), "Connect a model") != nullptr; }));
    CHECK(rig.shown() == kModules + "\n\n" + kText); // it stays
    CHECK(findButton(rig.section(), "Connect a model")->getTitle() == "Connect a model for the explanation");
    CHECK_FALSE(rig.setup().isVisible());
    click(rig.section(), "Connect a model");
    CHECK(rig.setup().isVisible());
}

TEST_CASE("An empty track and a session without a track have no explanation (F12)") {
    Rig rig;
    const bool isEmpty = GENERATE(false, true);
    if (isEmpty)
        click(rig.editor, "Add track");
    else
        for (const auto& track : rig.session().tracks)
            rig.processor->editSession([id = track.id](auto& c) { c.removeTrack(id); });
    rig.update();
    CHECK(rig.shown() == "This track has no sound yet.");
    CHECK_FALSE(findButton(rig.section(), kExplain)->isEnabled());
    CHECK_FALSE(findButton(rig.section(), "Copy")->isEnabled());
    click(rig.section(), "Code");
    CHECK(rig.shown() == "; This track has no code.");
}

TEST_CASE("A version that cannot play shows its saved explanation and its code (F12)") {
    Rig rig;
    rig.explain();
    Session session = rig.session();
    SECTION("The version belongs to a different backend") {
        session.tracks.front().versions.front().backendId = "other";
    }
    SECTION("The backend of the session is not there") { session.backendId = "other"; }
    REQUIRE(rig.processor->loadSessionText(saveSession(session)));
    rig.waitUntilIdle();
    rig.update();
    CHECK(rig.shown() == kNoPlay + "\n\n" + kText);
    CHECK_FALSE(findButton(rig.section(), kExplain)->isEnabled());
    click(rig.section(), "Copy");
    CHECK(rig.copied == rig.shown());
    click(rig.section(), "Code");
    click(rig.section(), "Copy");
    CHECK(rig.copied.contains("; --- "));
    CHECK(rig.copied == rig.shown());
}

TEST_CASE("The panel tells which version the model explains, if a different one plays (F12)") {
    Rig rig;
    const auto part = writePart(rig.track().current()->part, "");
    rig.processor->editSession([&, id = rig.track().id](auto& c) { c.importPart(id, part); });
    REQUIRE(runUntil([&] { return rig.track().versions.size() == 2; }));
    rig.waitUntilIdle();
    rig.update();
    click(rig.section(), kExplain);
    rig.processor->editSession([id = rig.track().id](auto& c) { c.selectVersion(id, 0); });
    REQUIRE(runUntil([&] { return rig.shown().contains("the explanation of version 2."); }));
    CHECK(findButton(rig.section(), kCancel) != nullptr);

    rig.model.answer(kAnswer);
    REQUIRE(runUntil([&] { return findButton(rig.section(), kExplain) != nullptr; }));
    CHECK(rig.shown() == kModules + "\n\n" + kProposal);
    CHECK(rig.announced.isEmpty()); // the panel shows a different version
    CHECK(rig.track().versions[1].explanation.has_value());
}

TEST_CASE("The register stays for all tracks, and also for a new window (F12)") {
    Rig rig;
    CHECK(findButton(rig.section(), "Explanation")->getToggleState());
    CHECK_FALSE(findButton(rig.section(), "Code")->getToggleState());

    click(rig.section(), "Code");
    CHECK(findButton(rig.section(), "Code")->getToggleState());
    CHECK_FALSE(findButton(rig.section(), "Explanation")->getToggleState());
    CHECK(rig.shown().contains("; --- "));
    CHECK(rig.text().getTitle() == "Code of the track, read-only");
    CHECK(findButton(rig.section(), kExplain) == nullptr);
    const auto firstCode = rig.shown();
    dynamic_cast<PluginEditor&>(rig.editor).actions().select(rig.session().tracks[1].id);
    rig.update();
    CHECK(rig.shown().contains("; --- "));
    CHECK(rig.shown() != firstCode);

    rig.closeEditor();
    auto& section = *findAll<ExplanationSection>(rig.openEditor()).front();
    CHECK(findButton(section, "Code")->getToggleState());
    click(section, "Explanation");
    CHECK(findAll<ReadOnlyText>(section).front()->getText().startsWith("Modules: "));
    CHECK(findButton(section, kExplain) != nullptr);
}

TEST_CASE("Copy copies the text of the open register (F12)") {
    Rig rig;
    rig.explain();
    click(rig.section(), "Copy");
    CHECK(rig.copied == kModules + "\n\n" + kText);
    click(rig.section(), "Code");
    click(rig.section(), "Copy");
    CHECK(rig.copied == rig.shown());
    CHECK(rig.copied.contains("; --- "));
}

TEST_CASE("The keyboard reaches all parts of the explanation and reads the text (F12)") {
    Rig rig;
    std::string sentences;
    for (int i = 0; i < 60; ++i)
        sentences += "This is a sentence. ";
    rig.explain(R"({"soundDesign":")" + sentences + R"(","composition":"The end."})");
    FakeWindow window(rig.editor);
    window.activate();
    CHECK(rig.scrollPosition() == 0); // the first line and its margin show

    findButton(rig.section(), "Explanation")->grabKeyboardFocus();
    const auto focused = [] { return juce::Component::getCurrentlyFocusedComponent(); };
    juce::StringArray titles;
    for (int i = 0; i < 5 && focused() != nullptr; ++i) {
        titles.add(focused()->getTitle().isNotEmpty() ? focused()->getTitle() : focused()->getName());
        window.press(juce::KeyPress::tabKey);
    }
    CHECK(titles == juce::StringArray("Explanation of the track", "Code of the track", "Copy",
                                      "Explain again", "Explanation of the track, read-only"));

    rig.text().grabKeyboardFocus();
    window.press(juce::KeyPress::pageDownKey);
    CHECK(rig.scrollPosition() > 0);
    window.press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    CHECK(rig.text().getCaretPosition() == rig.shown().length());
    window.press(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier);
    CHECK(rig.text().getHighlightedText() == ".");
}

TEST_CASE("The text takes no key that changes a text (F12)") {
    Rig rig;
    rig.explain();
    const auto before = rig.shown();
    using Key = juce::KeyPress;
    const auto command = juce::ModifierKeys::commandModifier;
    for (const auto& key : {Key(Key::backspaceKey), Key(Key::deleteKey), Key(Key::spaceKey), Key('a'),
                            Key('x', command, 0), Key('v', command, 0), Key('z', command, 0)})
        CHECK_FALSE(rig.text().keyPressed(key)); // the editor and the host get it
    CHECK(rig.shown() == before);
}

TEST_CASE("Cancel takes the focus of the button, and gives it back (F12, U6)") {
    Rig rig;
    FakeWindow window(rig.editor);
    window.activate();
    findButton(rig.section(), kExplain)->grabKeyboardFocus();
    window.press(juce::KeyPress::returnKey);
    REQUIRE(runUntil([&] { return findButton(rig.section(), kCancel) != nullptr; }));
    CHECK(findButton(rig.section(), kCancel)->hasKeyboardFocus(false));
    window.press(juce::KeyPress::returnKey);
    REQUIRE(runUntil([&] { return findButton(rig.section(), kExplain) != nullptr; }));
    CHECK(findButton(rig.section(), kExplain)->hasKeyboardFocus(false));
}

TEST_CASE("A new window shows a saved explanation from its first line (F12)") {
    Rig rig;
    std::string sentences;
    for (int i = 0; i < 60; ++i)
        sentences += "This is a sentence. ";
    rig.explain(R"({"soundDesign":")" + sentences + R"(","composition":"The end."})");
    const auto saved = rig.processor->saveSessionText();
    rig.closeEditor();
    REQUIRE(rig.processor->loadSessionText(saved));
    rig.waitUntilIdle();
    auto& text = *findAll<ReadOnlyText>(rig.openEditor()).front();
    rig.update();
    CHECK(text.getText().contains("Composition\nThe end."));
    CHECK(findAll<juce::Viewport>(text).front()->getViewPositionY() == 0);
}
