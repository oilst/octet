// The session file of the standalone app (requirement A3). The tests answer the questions, so no dialog
// opens.
#include "ShellTestSupport.h"
#include "TemporaryFolder.h"
#include "octet/core/PartJson.h"
#include "standalone/Recorder.h"
#include "standalone/SessionDocument.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

struct App : TemporaryFolder, Host {
    enum Button { cancel = 0, save = 1, discard = 2 };

    App()
        : Host(juce::AudioProcessor::wrapperType_Standalone),
          settings(folder.getChildFile("test.settings"), juce::PropertiesFile::Options()),
          document(*processor, settings) {
        prepare();
        waitUntilIdle();
        document.showMessageBox = [this](const juce::MessageBoxOptions& options,
                                         std::function<void(int)> answer) {
            questions.add(options.getMessage());
            if (answer)
                answer(button);
        };
    }

    /// Returns true if the app can continue, for example quit.
    bool askToSave() {
        bool continues = false;
        document.askToSaveThen([&] { continues = true; });
        return continues;
    }
    void changePrompt(const std::string& text) {
        processor->editSession([&](SessionController& c) { c.setPrompt(c.session().tracks[0].id, text); });
    }

    juce::PropertiesFile settings;
    SessionDocument document;
    Button button = cancel;
    juce::StringArray questions;
};

} // namespace

TEST_CASE("A session goes to a file and comes back") {
    App app;
    const auto file = app.folder.getChildFile("One.octet");
    REQUIRE(file.replaceWithText(app.processor->saveSessionText()));
    CHECK(app.document.name() == "Untitled");
    app.document.open(file);
    CHECK(app.document.name() == "One");
    CHECK(app.document.recentFiles().getNumFiles() == 1);
    CHECK_FALSE(app.document.hasUnsavedChanges());

    app.changePrompt("new text");
    CHECK(app.document.hasUnsavedChanges());
    app.document.save();
    CHECK_FALSE(app.document.hasUnsavedChanges());
    CHECK(file.loadFileAsString().contains("new text"));

    app.document.createNew();
    CHECK(app.document.name() == "Untitled");
    CHECK(app.session().tracks[0].versions.empty());
    CHECK(app.questions.isEmpty());

    app.document.open(file);
    SessionDocument next(*app.processor, app.settings); // the next start of the app
    next.restoreLastSession();
    CHECK(next.name() == "One");
    CHECK(app.session().tracks[0].prompt == "new text");
}

TEST_CASE("The app asks before changes get lost") {
    App app;
    CHECK(app.askToSave());
    CHECK(app.questions.isEmpty());
    app.changePrompt("new text");
    CHECK_FALSE(app.askToSave()); // Cancel
    CHECK(app.questions.size() == 1);
    app.button = App::discard;
    CHECK(app.askToSave());

    const auto file = app.folder.getChildFile("Two.octet");
    REQUIRE(file.replaceWithText("{}"));
    app.document.open(file); // not a session: a message, and the session stays
    CHECK(app.session().tracks[0].prompt == "new text");
    CHECK(app.document.name() == "Untitled");
}

TEST_CASE("The app also asks while a track waits for a new version") {
    App app;
    std::uint64_t id = 0;
    std::string part;
    app.processor->gate().edit([&](SessionController& c) {
        id = c.session().tracks[0].id;
        part = writePart(c.session().tracks[1].current()->part, "new");
    });
    app.processor->editSession([&](SessionController& c) { c.importPart(id, part); });
    CHECK_FALSE(app.askToSave());
    REQUIRE(app.questions.size() == 1);
    CHECK(app.questions[0].contains("waits for a new version"));
    app.waitUntilIdle();
    CHECK(app.session().tracks[0].versions.size() == 2);
    CHECK(app.document.hasUnsavedChanges());
}

TEST_CASE("The load of an opened session is not a change") {
    App app;
    app.processor->gate().edit([&](SessionController& c) {
        c.replaceSession(c.session());
        REQUIRE(c.isBusy());
    });
    CHECK(app.askToSave());
    CHECK(app.questions.isEmpty());
}

TEST_CASE("The document tells the app before a different session replaces the current one") { // A4
    App app;
    const auto file = app.folder.getChildFile("One.octet");
    REQUIRE(file.replaceWithText(app.processor->saveSessionText()));
    app.changePrompt("new text");
    app.processor->transport().play();
    int calls = 0;
    app.document.beforeSessionChange = [&] {
        ++calls;
        CHECK(app.session().tracks[0].prompt == "new text");
        CHECK(app.processor->transport().isPlaying());
    };
    const auto change = GENERATE(0, 1, 2);
    const auto run = [&] {
        if (change == 0)
            app.document.createNew();
        else if (change == 1)
            app.document.openExample();
        else
            app.document.open(file);
    };
    run(); // Cancel
    CHECK(app.questions.size() == 1);
    CHECK(calls == 0);
    app.button = App::discard;
    run();
    CHECK(calls == 1);
    CHECK(app.session().tracks[0].prompt != "new text");
    CHECK_FALSE(app.processor->transport().isPlaying());
}

TEST_CASE("A recording ends with its full bars when a different session opens") { // A4
    App app;
    Recorder recorder(*app.processor, app.settings, [&] { return app.document.name(); });
    const auto recordings = app.folder.getChildFile("Recordings");
    REQUIRE(recordings.createDirectory());
    recorder.setFolder(recordings);
    app.document.beforeSessionChange = [&] { recorder.interrupt(CaptureEnd::sessionChanged); };
    recorder.toggle();
    REQUIRE(runUntil([&] { return app.processor->transport().isPlaying(); }));
    app.play(100000); // one bar has 96000 samples
    const bool isSession = GENERATE(true, false);
    const auto file = app.folder.getChildFile("One.octet");
    REQUIRE(file.replaceWithText(isSession ? app.processor->saveSessionText() : "{}"));
    app.document.open(file);
    REQUIRE(runUntil([&] { return recorder.view().state == RecordingView::State::ready; }));
    // The message stays, although the document clears the notice.
    CHECK(app.processor->notice().startsWith(
        "The session changed, so the recording ended. Recorded 1 bar: \"Untitled 120bpm "));
    CHECK(app.document.name() == (isSession ? "One" : "Untitled"));
}
