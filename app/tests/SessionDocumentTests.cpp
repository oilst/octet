// The session file of the standalone app (requirement A3). The tests answer the questions, so no dialog
// opens.
#include "ShellTestSupport.h"
#include "octet/core/PartJson.h"
#include "standalone/SessionDocument.h"

using namespace octet;
using namespace octet::test;

namespace {

struct TemporaryFolder {
    TemporaryFolder()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getNonexistentChildFile("octet-test", "")) {
        REQUIRE(folder.createDirectory());
    }
    ~TemporaryFolder() { folder.deleteRecursively(); }
    juce::File folder;
};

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
