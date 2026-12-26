// The session file of the standalone app (requirement A3). The tests answer the questions, so no dialog
// opens.
#include "FileSizeLimit.h"
#include "ShellTestSupport.h"
#include "TemporaryFolder.h"
#include "octet/core/PartJson.h"
#include "octet/core/SessionCodec.h"
#include "standalone/Recorder.h"
#include "standalone/SessionDocument.h"
#include <catch2/generators/catch_generators.hpp>
#include <sys/stat.h>
#include <unistd.h>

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
    const auto file = app.folder.getChildFile("One.groovelm");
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

TEST_CASE("A session with the earlier file ending opens, and Save keeps its file") {
    App app;
    app.button = App::discard;
    app.changePrompt("old text");
    const auto file = app.folder.getChildFile("Old.octet");
    REQUIRE(file.replaceWithText(app.processor->saveSessionText()));
    app.document.createNew();
    app.document.open(file);
    CHECK(app.document.name() == "Old");
    CHECK(app.session().tracks[0].prompt == "old text");
    app.changePrompt("new text");
    app.document.save();
    CHECK(file.loadFileAsString().contains("new text"));
}

TEST_CASE("After a save that fails, the old session file and the changes are still there") { // A3
    App app;
    const auto file = app.folder.getChildFile("One.groovelm");
    const auto old = app.processor->saveSessionText();
    REQUIRE(file.replaceWithData(old.data(), old.size()));
    app.document.open(file);
    SECTION("the disk becomes full during the write") {
        app.changePrompt("new text");
        const FileSizeLimit limit(1000);
        REQUIRE(old.size() > 1000);
        app.document.save();
    }
    SECTION("the session is larger than a file that GrooveLM can open") {
        app.changePrompt(std::string(kMaxSessionTextBytes, 'x'));
        app.document.save();
        app.changePrompt("new text");
    }
    REQUIRE(app.questions.size() == 1);
    const bool isOld = file.loadFileAsString().toStdString() == old; // the full text would not help
    CHECK(isOld);
    CHECK(app.document.hasUnsavedChanges());
    CHECK(app.folder.getNumberOfChildFiles(juce::File::findFiles) == 2); // with the settings
    app.button = App::save;
    CHECK(app.askToSave());
    CHECK(file.loadFileAsString().contains("new text"));
}

TEST_CASE("A session file can be a link to a file in a different folder") { // A3
    App app;
    const auto real = app.folder.getChildFile("Shared/Real.octet");
    REQUIRE(real.create().wasOk());
    REQUIRE(real.replaceWithText(app.processor->saveSessionText()));
    const auto link = app.folder.getChildFile("Link.octet");
    REQUIRE(::symlink("Shared/Real.octet", link.getFullPathName().toRawUTF8()) == 0);
    app.document.open(link);
    app.changePrompt("new text");
    app.document.save();
    CHECK(app.document.name() == "Link");
    CHECK(link.isSymbolicLink());
    CHECK(real.loadFileAsString().contains("new text"));
}

TEST_CASE("The app does not wait for a pipe and does not read a file that is too large") { // A3
    App app;
    const auto file = app.folder.getChildFile("Bad.octet");
    const auto path = file.getFullPathName();
    juce::String problem;
    SECTION("a pipe") {
        REQUIRE(::mkfifo(path.toRawUTF8(), 0600) == 0);
        problem = "could not read the file";
    }
    SECTION("a file of 1 TB without data on the disk") {
        REQUIRE(file.create().wasOk());
        REQUIRE(::truncate(path.toRawUTF8(), 1'000'000'000'000) == 0);
        problem = "too large";
    }
    app.changePrompt("new text");
    app.button = App::discard;
    app.document.open(file);
    REQUIRE(app.questions.size() == 2); // the question about the changes, and the problem
    CHECK(app.questions[1].contains(problem));
    CHECK(app.document.name() == "Untitled");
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

    const auto file = app.folder.getChildFile("Two.groovelm");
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
    const auto file = app.folder.getChildFile("One.groovelm");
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
    const auto file = app.folder.getChildFile("One.groovelm");
    REQUIRE(file.replaceWithText(isSession ? app.processor->saveSessionText() : "{}"));
    app.document.open(file);
    REQUIRE(runUntil([&] { return recorder.view().state == RecordingView::State::ready; }));
    // The message stays, although the document clears the notice.
    CHECK(app.processor->notice().startsWith(
        "The session changed, so the recording ended. Recorded 1 bar: \"Untitled 120bpm "));
    CHECK(app.document.name() == (isSession ? "One" : "Untitled"));
}
