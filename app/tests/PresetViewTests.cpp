// The presets in the editor (F3): the menu, the load, and the window for the name (requirements P1 to P3, H6,
// U2, U6). The tests get the menus without a window of the system, and pick their items.
#include "EditorTestSupport.h"
#include "FakeWindow.h"
#include "SixteenKnobs.h"
#include <catch2/generators/catch_generators.hpp>
#include <optional>
#include <sys/stat.h>

using namespace octet;
using namespace octet::test;

namespace {

const juce::KeyPress kEscape(juce::KeyPress::escapeKey);

/// The text of the item can have an addition, for example "Kit (drums)".
juce::PopupMenu::Item* findItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator items(menu); items.next();)
        if (items.getItem().text == text || items.getItem().text.startsWith(text + " ("))
            return &items.getItem();
    return nullptr;
}

/// The lines of a menu without its submenus. A line that the user cannot select is in brackets.
juce::StringArray linesOf(const juce::PopupMenu& menu) {
    juce::StringArray lines;
    for (juce::PopupMenu::MenuItemIterator items(menu); items.next();) {
        const auto& item = items.getItem();
        if (!item.isSeparator)
            lines.add(item.isEnabled ? item.text : "[" + item.text + "]");
    }
    return lines;
}

struct Rig : OpenEditor {
    explicit Rig(const juce::File& presets = {}) : OpenEditor(nullptr, presets) {
        waitUntilIdle();
        update();
        dynamic_cast<PluginEditor&>(editor).actions().onShowMenu = [this](juce::PopupMenu& menu,
                                                                          juce::Component& target) {
            shownMenu = menu;
            menuTarget = &target;
        };
    }

    Track track(std::size_t index = 0) const { return session().tracks[index]; }
    TrackPad& pad(std::size_t index = 0) { return padOf(editor, track(index).id); }
    PresetNameWindow& nameWindow() { return *findAll<PresetNameWindow>(editor).front(); }
    juce::TextEditor& nameField() { return *findAll<juce::TextEditor>(nameWindow()).front(); }
    /// The message of the window for the name.
    juce::String message() { return findAll<TextBlock>(nameWindow()).back()->text(); }
    bool panelShows(const juce::String& text) {
        const auto blocks = findAll<TextBlock>(sidePanel());
        return std::any_of(blocks.begin(), blocks.end(), [&](const auto* block) {
            return block->isVisible() && block->text().contains(text);
        });
    }
    juce::File file(const juce::String& name) const {
        return presetFolder.getChildFile(name + PresetStore::kExtension);
    }
    juce::StringArray fileNames() const {
        juce::StringArray names;
        for (const auto& entry : PresetStore(presetFolder).list().entries)
            names.add(entry.name);
        return names;
    }

    /// Writes a preset of a version, as a different program with GrooveLM does.
    void store(const juce::String& name, const TrackVersion& version, PresetContent content) const {
        REQUIRE(PresetStore(presetFolder).save(name, writePreset(makePreset(version, content))));
    }
    /// Changes the current version of the first track.
    template <typename Change> void changeVersion(Change&& change) {
        auto next = session();
        auto& first = next.tracks[0];
        change(first.versions[static_cast<std::size_t>(first.currentVersion)]);
        REQUIRE(processor->loadSessionText(saveSession(next)));
        waitUntilIdle();
        update();
    }
    void makeEmptySession() {
        processor->editSession([](SessionController& c) { c.newSession(); });
        update();
    }

    /// The menu that opens after a click on "Presets" in the side panel.
    const juce::PopupMenu& openMenu() {
        click(sidePanel(), "Presets");
        return shownMenu;
    }
    juce::PopupMenu subMenu(const juce::String& name) {
        CAPTURE(name);
        const auto* item = findItem(shownMenu, name);
        REQUIRE(item != nullptr);
        REQUIRE(item->subMenu != nullptr);
        return *item->subMenu;
    }
    /// Selects an item of the menu that is open.
    void pick(const juce::String& subMenuName, const juce::String& text) {
        CAPTURE(text);
        const auto menu = subMenu(subMenuName);
        const auto* item = findItem(menu, text);
        REQUIRE(item != nullptr);
        REQUIRE(item->isEnabled);
        item->action();
        update();
    }
    void openNameWindow(const juce::String& saveItem = "Patch and composition...") {
        openMenu();
        pick("Save as preset", saveItem);
        REQUIRE(nameWindow().isVisible());
    }
    /// The text is there before JUCE tells the change.
    void typeName(const juce::String& text) {
        nameField().setText(text);
        update();
    }
    /// A press directly after the question does not count.
    static void waitBeforeReplace() { runMessages(0.6); }
    bool waitForVersion(int number) {
        return runUntil([&] {
            bool isReady = false;
            processor->gate().tryRead([&](const SessionController& c) {
                const auto& first = c.session().tracks.front();
                isReady = first.current() != nullptr && first.current()->number == number &&
                          c.status(first.id).phase == TrackPhase::ready;
            });
            return isReady;
        });
    }

    juce::PopupMenu shownMenu;
    juce::Component* menuTarget = nullptr;
};

} // namespace

// --- the menu ---

TEST_CASE("The menu of the presets has all commands, and opens from three places") { // F3, U2
    Rig rig;
    const juce::StringArray lines{"Save as preset", "Patch and composition", "Patches", "Compositions",
                                  "Factory library", "Examples", "Show presets in Finder"};
    CHECK(linesOf(rig.openMenu()) == lines);
    CHECK(rig.menuTarget == findButton(rig.sidePanel(), "Presets"));
    CHECK(findButton(rig.sidePanel(), "Presets")->getTooltip() ==
          "Saves this track as a preset, or loads a preset or an example.");
    for (const char* kind : {"Patch and composition", "Patches", "Compositions"})
        CHECK(linesOf(rig.subMenu(kind)) == juce::StringArray{"[No presets]"});
    CHECK(linesOf(rig.subMenu("Save as preset")) ==
          juce::StringArray{"Patch and composition...", "Only the patch...", "Only the composition..."});
    const auto examples = linesOf(rig.subMenu("Examples"));
    CHECK(examples.contains("Dub chords"));
    const auto factory = rig.subMenu("Factory library");
    CHECK(linesOf(factory) ==
          juce::StringArray{"Bass", "Chords", "Drums", "Melody", "Percussion", "Texture"});
    CHECK(linesOf(*findItem(factory, "Drums")->subMenu) == juce::StringArray{"Attic Tape House (drums, 4 knobs)"});

    click(rig.pad(2), "Menu of track 3");
    CHECK(rig.menuTarget == findButton(rig.pad(2), "Menu of track 3"));
    CHECK(linesOf(rig.shownMenu) == juce::StringArray{"Duplicate", "Remove", "Move left", "Move right",
                                                      "Copy track", "Paste track", "Presets"});
    CHECK(linesOf(rig.subMenu("Presets")) == lines);
    CHECK(findButton(rig.pad(2), "Menu of track 3")->getTooltip() ==
          "Duplicate, remove, move, copy or paste this track, or use its presets");
}

TEST_CASE("The button for the presets on a pad selects the track") { // F3, U2, U6
    Rig rig;
    auto* button = findButton(rig.pad(2), "Presets of track 3");
    REQUIRE(button != nullptr);
    CHECK(button->getTooltip() == "Save or load a preset");
    CHECK(button->getWantsKeyboardFocus());
    CHECK(button->getX() > findButton(rig.pad(2), "Generate track 3 again")->getRight());
    CHECK(button->getRight() < findButton(rig.pad(2), "Menu of track 3")->getX());
    click(rig.pad(2), "Presets of track 3");
    CHECK(rig.menuTarget == button);
    CHECK(rig.pad(2).getTitle().endsWith("selected"));
    CHECK(findItem(rig.shownMenu, "Show presets in Finder") != nullptr);

    rig.pick("Save as preset", "Only the patch..."); // the menu is for this track
    CHECK(rig.nameField().getText() == juce::String(rig.track(2).current()->part.title));
}

TEST_CASE("A preset of the factory library loads as a new version") { // F3, P2
    Rig rig;
    rig.openMenu();
    const auto factory = rig.subMenu("Factory library");
    const auto* chords = findItem(factory, "Chords");
    REQUIRE((chords != nullptr && chords->subMenu != nullptr));
    const auto* item = findItem(*chords->subMenu, "Washed Signal");
    REQUIRE((item != nullptr && item->isEnabled));
    const int before = rig.track().current()->number;
    item->action();
    REQUIRE(rig.waitForVersion(before + 1));
    CHECK(rig.track().current()->part.title == "Washed Signal");
    CHECK(rig.fileNames().isEmpty()); // the folder of the user does not change
}

TEST_CASE("The menu shows each preset in its submenu, and tells what does not fit") { // F3, P3, F7
    Rig rig;
    auto version = *rig.track().current();
    version.part.knobs = KnobList();
    version.part.pitched = false;
    rig.store("Tom kit", version, PresetContent::patch);
    version.part.pitched = true;
    rig.store("Acid", version, PresetContent::patch);
    rig.store("Old line", version, PresetContent::composition); // it has no knobs
    version.part.knobs = makeSixteenKnobs();
    for (const char* name : {"Bass 10", "Bass 2"})
        rig.store(name, version, PresetContent::patchAndComposition);
    rig.store("Pluck", version, PresetContent::patch);
    rig.store("Line", version, PresetContent::composition);
    version.part.pitched = false;
    rig.store("Kit", version, PresetContent::patch);
    rig.store("Beat", version, PresetContent::composition);
    rig.store("Groove", version, PresetContent::patchAndComposition);
    version.backendId = "other";
    version.part.pitched = true;
    rig.store("Fat bass", version, PresetContent::patch);
    rig.store("Both", version, PresetContent::patchAndComposition);
    rig.store("Notes only", version, PresetContent::composition); // the notes do not need a backend
    REQUIRE(rig.file("Bad").replaceWithText("no"));
    REQUIRE(rig.file("Session").replaceWithText("{}"));

    CHECK(linesOf(rig.openMenu()) ==
          juce::StringArray{"Save as preset", "Patch and composition", "Patches", "Compositions",
                            "Factory library", "Examples", "Not usable (2)", "Show presets in Finder"});
    CHECK(linesOf(rig.subMenu("Patch and composition")) ==
          juce::StringArray{"Bass 2", "Bass 10", "[Both (needs the backend \"other\")]", "Groove (drums)"});
    CHECK(linesOf(rig.subMenu("Patches")) ==
          juce::StringArray{"Acid (4 knobs)", "[Fat bass (needs the backend \"other\")]", "Kit (drums)",
                            "Pluck", "Tom kit (drums, 4 knobs)"});
    CHECK(linesOf(rig.subMenu("Compositions")) ==
          juce::StringArray{"Beat (drums)", "Line", "Notes only", "Old line"});
    CHECK(linesOf(rig.subMenu("Not usable (2)")) ==
          juce::StringArray{"[Bad: The JSON text has an error near line 1.]",
                            "[Session: This is not a GrooveLM preset.]"});

    rig.makeEmptySession();
    CHECK(linesOf(rig.openMenu())[0] == "[Save as preset]");
    CHECK(linesOf(rig.subMenu("Compositions")) ==
          juce::StringArray{"[Load a patch first]", "[Beat (drums)]", "[Line]", "[Notes only]",
                            "[Old line]"});
    CHECK(linesOf(rig.subMenu("Patches")).contains("Pluck"));
}

TEST_CASE("The menu tells if the folder has more presets than it can show") { // F3
    Rig rig;
    REQUIRE(rig.presetFolder.createDirectory());
    for (std::size_t i = 0; i <= PresetStore::kMaxFiles; ++i)
        REQUIRE(rig.file(juce::String(static_cast<int>(i))).replaceWithText("{}"));
    const auto lines = linesOf(rig.openMenu());
    CHECK(lines.contains("[GrooveLM shows only the first 500 presets.]"));
    CHECK(lines.contains("Not usable (500)"));
}

TEST_CASE("A track without a note that plays can save only its patch") { // F3
    Rig rig;
    rig.changeVersion([](TrackVersion& version) {
        version.part.steps = 4;
        version.part.notes = {{2.0, 0.25, 60, 0.8}}; // after the end
    });
    rig.openMenu();
    CHECK(linesOf(rig.subMenu("Save as preset")) ==
          juce::StringArray{"[Patch and composition...]", "Only the patch...", "[Only the composition...]"});
}

TEST_CASE("Without the backend of the session, the user can save but not load") { // F3, S3
    Rig rig;
    auto session = rig.session();
    session.backendId = "other";
    REQUIRE(rig.processor->loadSessionText(saveSession(session)));
    rig.update();
    CHECK(linesOf(rig.openMenu()) ==
          juce::StringArray{"Save as preset", "[Patch and composition]", "[Patches]", "[Compositions]",
                            "[Factory library]", "Examples", "Show presets in Finder"});
    CHECK(linesOf(rig.subMenu("Compositions"))[0] == "[Load a patch first]");
}

// --- load ---

TEST_CASE("A preset loads as a new version and changes only what it contains") { // F3, P2
    Rig rig;
    const auto before = *rig.track().current();
    auto other = *rig.track(1).current();
    other.prompt = "a different prompt";
    const auto [kind, subMenu] =
        GENERATE(std::pair(PresetContent::patchAndComposition, "Patch and composition"),
                 std::pair(PresetContent::patch, "Patches"),
                 std::pair(PresetContent::composition, "Compositions"));
    rig.store("Mine", other, kind);
    rig.openMenu();
    REQUIRE(rig.presetFolder.deleteRecursively()); // the menu keeps what it read
    rig.pick(subMenu, "Mine");
    REQUIRE(rig.waitForVersion(2));
    rig.update();

    const auto track = rig.track();
    const auto& version = *track.current();
    CHECK(track.versions.size() == 2);
    CHECK(track.versions[0] == before);
    CHECK(version.origin == VersionOrigin::preset);
    CHECK((version.part.code == other.part.code) == (kind != PresetContent::composition));
    CHECK((version.part.notes == other.part.notes) == (kind != PresetContent::patch));
    CHECK((version.part.title == other.part.title) == (kind != PresetContent::composition));
    CHECK((track.prompt == "a different prompt") == (kind != PresetContent::composition));
    CHECK(rig.pad().getTitle().contains("preset v2"));
}

TEST_CASE("A plugin loads a preset that the standalone app saved") { // F3, P1, P2, P3
    Host app(juce::AudioProcessor::wrapperType_Standalone);
    auto& window = app.openEditor();
    app.waitUntilIdle();
    const auto saved = *app.session().tracks[1].current();
    dynamic_cast<PluginEditor&>(window).actions().onPresetSave(
        makePreset(saved, PresetContent::patchAndComposition), "From the app", "");
    click(*findAll<PresetNameWindow>(window).front(), "Save");

    Rig plugin(app.presetFolder);
    REQUIRE(plugin.track().current()->part.title != saved.part.title);
    plugin.openMenu();
    plugin.pick("Patch and composition", "From the app");
    REQUIRE(plugin.waitForVersion(2));
    CHECK(plugin.track().current()->part.title == saved.part.title);
    CHECK(plugin.track().current()->part.code == saved.part.code);
    CHECK(plugin.track().current()->part.notes == saved.part.notes);
}

TEST_CASE("Cancel stops the load of a preset, and the host heard of the load") { // F3, G10, H6
    Rig rig;
    rig.store("Mine", *rig.track(1).current(), PresetContent::patchAndComposition);
    rig.openMenu();
    const auto id = rig.track().id;
    const auto menu = rig.subMenu("Patch and composition");
    rig.log.clear();
    findItem(menu, "Mine")->action();
    rig.processor->gate().edit([&](SessionController& c) { // the host does not hear of this edit
        CHECK(c.status(id).phase == TrackPhase::checking);
        c.cancelWork(id);
    });
    rig.waitUntilIdle();
    CHECK(rig.log.projectChanges == 1);
    CHECK(rig.track().versions.size() == 1);
    CHECK(rig.pad().getTitle().contains("example v1"));
}

TEST_CASE("A patch in an empty track plays a test pattern") { // F3, P2
    Rig rig;
    rig.store("Pluck", *rig.track(1).current(), PresetContent::patch);
    rig.makeEmptySession();
    rig.openMenu();
    rig.pick("Patches", "Pluck");
    REQUIRE(rig.waitForVersion(1));
    rig.update();
    CHECK(rig.panelShows("The track had no notes, so GrooveLM added a test pattern."));
}

TEST_CASE("A preset that does not fit any more when the user selects it gives the reason") { // F3
    Rig rig;
    rig.store("Line", *rig.track(1).current(), PresetContent::composition);
    rig.openMenu();
    auto session = rig.session(); // the same track, but without its sound
    session.tracks[0].versions.clear();
    session.tracks[0].currentVersion = -1;
    REQUIRE(rig.processor->loadSessionText(saveSession(session)));
    rig.pick("Compositions", "Line");
    CHECK(rig.panelShows("GrooveLM cannot load the preset. Reason: The track has no sound. "
                         "Load a patch first."));
    CHECK(rig.track().versions.empty());
}

TEST_CASE("The items of a menu do nothing after the editor closed") { // F3
    Rig rig;
    rig.store("Mine", *rig.track(1).current(), PresetContent::patch);
    rig.openMenu();
    const auto load = findItem(rig.subMenu("Patches"), "Mine")->action;
    const auto save = findItem(rig.subMenu("Save as preset"), "Only the patch...")->action;
    rig.closeEditor();
    load();
    save();
    rig.waitUntilIdle();
    CHECK(rig.track().versions.size() == 1);
}

// --- save ---

TEST_CASE("Return accepts the proposed name and writes the file") { // F3, P1, H6
    Rig rig;
    const auto before = rig.session();
    const auto title = juce::String(rig.track().current()->part.title);
    const auto [item, kind, description] =
        GENERATE(table<const char*, PresetContent, const char*>(
            {{"Patch and composition...", PresetContent::patchAndComposition,
              "Patch and composition of track 1"},
             {"Only the patch...", PresetContent::patch, "Patch of track 1"},
             {"Only the composition...", PresetContent::composition,
              "Composition of track 1, without step values"}}));
    rig.log.clear();
    rig.openNameWindow(item);
    CHECK(findAll<TextBlock>(rig.nameWindow())[0]->getTitle() == "Save a preset");
    CHECK(findAll<TextBlock>(rig.nameWindow())[1]->text() == description);
    CHECK(rig.message().isEmpty());
    CHECK(rig.nameField().getText() == title);
    CHECK(rig.nameField().getHighlightedText() == title);
    CHECK(rig.fileNames().isEmpty());

    CHECK(pressKey(rig.nameField(), juce::KeyPress(juce::KeyPress::returnKey)));
    rig.update();
    CHECK_FALSE(rig.nameWindow().isVisible());
    REQUIRE(rig.fileNames() == juce::StringArray{title});
    const auto entry = PresetStore(rig.presetFolder).list().entries[0];
    REQUIRE(entry.preset != nullptr);
    CHECK(*entry.preset == makePreset(*before.tracks[0].current(), kind));
    CHECK(rig.session() == before);
    CHECK(rig.log.projectChanges == 0);
    CHECK(rig.log.values.empty());
}

TEST_CASE("The preset has the version that played when the user selected the item") { // F3, P1
    Rig rig;
    const auto before = *rig.track().current();
    rig.openNameWindow();
    rig.processor->editSession([](SessionController& c) { c.newSession(); }); // the track is gone
    rig.update();
    CHECK(rig.nameWindow().isVisible());
    click(rig.nameWindow(), "Save");
    const auto listing = PresetStore(rig.presetFolder).list();
    REQUIRE(listing.entries.size() == 1);
    CHECK(*listing.entries[0].preset == makePreset(before, PresetContent::patchAndComposition));
}

TEST_CASE("Only a second press replaces a preset with the same name") { // F3, P1
    Rig rig;
    const auto version = *rig.track().current();
    const auto title = juce::String(version.part.title);
    REQUIRE(PresetStore(rig.presetFolder).save(title, "old"));
    const auto content = [&] { return rig.file(title).loadFileAsString(); };
    rig.openNameWindow();
    CHECK(rig.nameField().getText() == title + " 2"); // the proposal is always free
    const auto press = [&, byKey = GENERATE(true, false)](const juce::String& button) {
        REQUIRE(findButton(rig.nameWindow(), button) != nullptr);
        if (byKey)
            pressKey(rig.nameField(), juce::KeyPress(juce::KeyPress::returnKey));
        else
            click(rig.nameWindow(), button);
        rig.update();
    };
    const auto question = "A preset with the name \"" + title + "\" exists.";

    rig.typeName(title);
    CHECK(rig.message().isEmpty());
    press("Save");
    CHECK(rig.message() == question);
    CHECK(content() == "old");
    CHECK(findButton(rig.nameWindow(), "Save") == nullptr);

    rig.typeName(title + " x"); // a different name brings Save back
    CHECK(rig.message().isEmpty());
    CHECK(findButton(rig.nameWindow(), "Replace") == nullptr);
    rig.typeName(title);
    press("Save");
    CHECK(rig.message() == question);
    CHECK(content() == "old");

    rig.waitBeforeReplace();
    press("Replace");
    CHECK_FALSE(rig.nameWindow().isVisible());
    CHECK(content().toStdString() == writePreset(makePreset(version, PresetContent::patchAndComposition)));
    CHECK(rig.fileNames() == juce::StringArray{title});

    rig.openNameWindow(); // the next save asks again
    CHECK(rig.message().isEmpty());
    CHECK(findButton(rig.nameWindow(), "Save") != nullptr);
}

TEST_CASE("Replace is only for the name that the message shows") { // F3
    Rig rig;
    const PresetStore store(rig.presetFolder);
    REQUIRE(store.save("One", "1"));
    REQUIRE(store.save("Two", "2"));
    rig.openNameWindow();
    rig.typeName("One");
    click(rig.nameWindow(), "Save");
    auto* button = findButton(rig.nameWindow(), "Replace");
    REQUIRE(button != nullptr);
    rig.nameField().setText("Two"); // JUCE tells the change later, with a message
    button->onClick();
    CHECK(rig.message() == "A preset with the name \"Two\" exists.");
    CHECK(rig.file("One").loadFileAsString() == "1");
    CHECK(rig.file("Two").loadFileAsString() == "2");
    rig.update(); // the late message changes nothing
    CHECK(rig.message() == "A preset with the name \"Two\" exists.");
    rig.waitBeforeReplace();
    click(rig.nameWindow(), "Replace");
    CHECK(rig.file("One").loadFileAsString() == "1");
    CHECK(rig.file("Two").loadFileAsString() != "2");
}

TEST_CASE("A double-click or a key that repeats does not replace a preset") { // F3, P1
    Rig rig;
    REQUIRE(PresetStore(rig.presetFolder).save("Fat bass", "old"));
    const auto content = [&] { return rig.file("Fat bass").loadFileAsString(); };
    auto& nameWindow = rig.nameWindow();
    FakeWindow window(rig.editor);
    window.activate();
    rig.openNameWindow();
    rig.typeName("Fat bass");
    const auto pressReturn = [&] { window.press(juce::KeyPress::returnKey); }; // needs 0.1 seconds
    SECTION("two clicks, one directly after the other") {
        auto* button = findButton(nameWindow, "Save");
        button->onClick();
        button->onClick();
    }
    SECTION("two events of the key") {
        for (int i = 0; i < 2; ++i)
            window.getPeer()->handleKeyPress(juce::KeyPress(juce::KeyPress::returnKey));
        rig.update();
    }
    SECTION("a key that repeats for a longer time than the pause") {
        for (int i = 0; i < 9; ++i)
            pressReturn();
    }
    SECTION("the first repeat of the key comes late") {
        bool isDown = true;
        nameWindow.isReturnDown = [&] { return isDown; };
        pressReturn();
        runMessages(1.0);
        window.getPeer()->handleKeyUpOrDown(true); // the system sends it before each repeat
        pressReturn();
        REQUIRE(nameWindow.isVisible());
        CHECK(content() == "old");
        isDown = false;
        window.getPeer()->handleKeyUpOrDown(false);
    }
    REQUIRE(nameWindow.isVisible());
    CHECK(rig.message() == "A preset with the name \"Fat bass\" exists.");
    CHECK(content() == "old");
    rig.waitBeforeReplace(); // now the press is an answer
    pressReturn();
    CHECK_FALSE(nameWindow.isVisible());
    CHECK(content() != "old");
}

TEST_CASE("If the host does not tell that the key is up, the user can still replace a preset") { // F3
    Rig rig;
    REQUIRE(PresetStore(rig.presetFolder).save("Fat bass", "old"));
    rig.nameWindow().isReturnDown = [] { return true; };
    rig.openNameWindow();
    rig.typeName("Fat bass");
    click(rig.nameWindow(), "Save");
    runMessages(2.6);
    click(rig.nameWindow(), "Replace");
    CHECK_FALSE(rig.nameWindow().isVisible());
}

TEST_CASE("The user cannot replace a folder that has the name of a preset") { // F3
    Rig rig;
    REQUIRE(rig.file("Fold").createDirectory());
    rig.openNameWindow();
    rig.typeName("Fold");
    for (int i = 0; i < 2; ++i) {
        click(rig.nameWindow(), "Save");
        CHECK(rig.message() == "A folder has the name \"Fold\". Type a different name.");
        CHECK(findButton(rig.nameWindow(), "Replace") == nullptr);
    }
    rig.typeName("Fold 2");
    CHECK(rig.message().isEmpty());
    click(rig.nameWindow(), "Save");
    CHECK(rig.fileNames() == juce::StringArray{"Fold 2"});
}

TEST_CASE("Without a usable character in the name, Save is disabled") { // F3
    Rig rig;
    rig.openNameWindow();
    const auto name = GENERATE("", "  ", "???");
    rig.typeName(name);
    CHECK(rig.message() == "Type a name.");
    CHECK_FALSE(findButton(rig.nameWindow(), "Save")->isEnabled());
    pressKey(rig.nameField(), juce::KeyPress(juce::KeyPress::returnKey));
    rig.update();
    CHECK(rig.nameWindow().isVisible());
    CHECK_FALSE(rig.presetFolder.exists());
    rig.typeName("Bass/2");
    CHECK(rig.message().isEmpty());
    click(rig.nameWindow(), "Save");
    CHECK(rig.fileNames() == juce::StringArray{"Bass2"});
}

TEST_CASE("The name has 60 characters at most") { // F3
    Rig rig;
    rig.openNameWindow();
    rig.nameField().insertTextAtCaret(juce::String::repeatedString("ab", 50)); // it replaces the proposal
    CHECK(rig.nameField().getText() == juce::String::repeatedString("ab", 30));
}

TEST_CASE("If the write fails, the window stays open, and the user can try again") { // F3
    Rig rig;
    REQUIRE(rig.presetFolder.createDirectory());
    const auto path = rig.presetFolder.getFullPathName();
    REQUIRE(::chmod(path.toRawUTF8(), 0500) == 0);
    rig.openNameWindow();
    click(rig.nameWindow(), "Save");
    REQUIRE(::chmod(path.toRawUTF8(), 0700) == 0);
    CHECK(rig.nameWindow().isVisible());
    CHECK(rig.message() ==
          "GrooveLM could not write the preset. Examine the free space and the permissions of the folder.");
    CHECK(rig.fileNames().isEmpty());
    click(rig.nameWindow(), "Save");
    CHECK_FALSE(rig.nameWindow().isVisible());
    CHECK(rig.fileNames().size() == 1);
}

TEST_CASE("Escape, Cancel and a click outside close the window without a file, and the focus goes back") {
    Rig rig; // F3, U6
    FakeWindow window(rig.editor);
    window.activate();
    auto* button = findButton(rig.sidePanel(), "Presets");
    button->grabKeyboardFocus();
    REQUIRE(button->hasKeyboardFocus(false));
    rig.openNameWindow();
    auto& nameWindow = rig.nameWindow();
    CHECK(rig.nameField().hasKeyboardFocus(false));
    CHECK_FALSE(rig.sidePanel().isAccessible()); // a screen reader stays in the window
    CHECK_FALSE(rig.header().isAccessible());
    CHECK_FALSE(findAll<StepSequencer>(rig.editor).front()->isAccessible());

    auto* panel = findButton(nameWindow, "Cancel");
    const auto inside = panel->getBounds().getTopLeft().translated(-10, 0).toFloat();
    nameWindow.mouseDown(mouseAt(nameWindow, inside, inside));
    CHECK(nameWindow.isVisible());
    const int way = GENERATE(0, 1, 2, 3);
    if (way == 0) {
        window.press(juce::KeyPress::escapeKey);
    } else if (way == 1) {
        click(nameWindow, "Cancel");
    } else if (way == 2) {
        const juce::Point<float> outside(5.0f, 5.0f);
        REQUIRE(rig.editor.getComponentAt(outside) == &nameWindow); // it covers the content
        nameWindow.mouseDown(mouseAt(nameWindow, outside, outside));
    } else {
        findButton(nameWindow, "Save")->grabKeyboardFocus();
        window.press(juce::KeyPress::escapeKey);
    }
    rig.update();
    CHECK_FALSE(nameWindow.isVisible());
    CHECK_FALSE(rig.presetFolder.exists());
    CHECK(button->hasKeyboardFocus(false));
    CHECK(rig.sidePanel().isAccessible());
    CHECK(findAll<StepSequencer>(rig.editor).front()->isAccessible());
}

TEST_CASE("The keyboard stays in the window for the name") { // F3, U6, A1
    Host host(juce::AudioProcessor::wrapperType_Standalone);
    auto& editor = dynamic_cast<PluginEditor&>(host.openEditor());
    host.waitUntilIdle();
    editor.actions().onPresetSave(makePreset(*host.session().tracks[0].current(), PresetContent::patch),
                                  "Bass", "Patch of track 1");
    auto& nameWindow = *findAll<PresetNameWindow>(editor).front();
    REQUIRE(nameWindow.isVisible());
    juce::StringArray names;
    for (auto* component : nameWindow.createKeyboardFocusTraverser()->getAllComponents(&nameWindow)) {
        const auto* button = dynamic_cast<juce::Button*>(component);
        names.add(button != nullptr ? button->getButtonText() : component->getTitle());
    }
    CHECK(names == juce::StringArray{"Name of the preset", "Cancel", "Save"});

    {
        FakeWindow window(editor);
        window.activate();
        editor.grabKeyboardFocus();
        for (int i = 0; i < 5; ++i) {
            window.press(juce::KeyPress::tabKey);
            CAPTURE(i);
            CHECK(nameWindow.hasKeyboardFocus(true));
        }
        for (auto* button : findAll<juce::Button>(nameWindow))
            CHECK_FALSE(pressKey(*button, juce::KeyPress(juce::KeyPress::spaceKey)));
        const auto undo = juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0);
        CHECK_FALSE(pressKey(*findButton(nameWindow, "Save"), undo));
        auto& field = *findAll<juce::TextEditor>(nameWindow).front();
        field.selectAll();
        CHECK(pressKey(field, juce::KeyPress('a', {}, 'a')));
        CHECK(pressKey(field, juce::KeyPress(juce::KeyPress::spaceKey, {}, ' ')));
        CHECK(pressKey(field, juce::KeyPress('b', {}, 'b')));
        CHECK(field.getText() == "a b");
        CHECK_FALSE(host.processor->transport().isPlaying());
    }
    host.closeEditor(); // the name window is open: GrooveLM saves nothing
    CHECK_FALSE(host.presetFolder.exists());
}

TEST_CASE("The window for the name shows all texts in each window size") { // F3, U8
    Rig rig;
    const auto [width, height] = GENERATE(std::pair(800, 512), std::pair(1180, 756), std::pair(1600, 1024));
    rig.editor.setSize(width, height);
    REQUIRE(rig.presetFolder.createDirectory());
    const auto longName = juce::String::repeatedString("W", 60);
    REQUIRE(PresetStore(rig.presetFolder).save(longName, "old"));
    const auto checkLayout = [&] {
        auto& nameWindow = rig.nameWindow();
        CHECK(nameWindow.getBounds() == rig.editor.getLocalBounds());
        const auto parts = nameWindow.getChildren();
        for (int i = 0; i < parts.size(); ++i) {
            CHECK(nameWindow.getLocalBounds().contains(parts[i]->getBounds()));
            if (auto* block = dynamic_cast<TextBlock*>(parts[i]))
                CHECK(block->getHeight() >= block->heightFor(block->getWidth()));
            for (int j = i + 1; j < parts.size(); ++j)
                CHECK_FALSE(parts[i]->getBounds().intersects(parts[j]->getBounds()));
        }
    };
    rig.openNameWindow("Only the composition...");
    checkLayout();
    rig.typeName(longName);
    click(rig.nameWindow(), "Save");
    REQUIRE(rig.message().contains(longName));
    checkLayout();
    rig.waitBeforeReplace();
    REQUIRE(::chmod(rig.presetFolder.getFullPathName().toRawUTF8(), 0500) == 0);
    click(rig.nameWindow(), "Replace");
    REQUIRE(::chmod(rig.presetFolder.getFullPathName().toRawUTF8(), 0700) == 0);
    REQUIRE(rig.message().startsWith("GrooveLM could not write"));
    checkLayout();
    REQUIRE(rig.file(longName).deleteFile());
    REQUIRE(rig.file(longName).createDirectory());
    click(rig.nameWindow(), "Replace");
    REQUIRE(rig.message().startsWith("A folder has the name"));
    checkLayout();
}
