// The files of the presets (F3): the names, the order, and files that GrooveLM cannot use.
#include "FileSizeLimit.h"
#include "TemporaryFolder.h"
#include "plugin/PresetStore.h"
#include <array>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

using namespace octet;
using namespace octet::test;

namespace {

/// A preset with `numNotes` notes. The title is only in the file, and not in its name.
std::string presetText(const std::string& title = "A title", int numNotes = 1) {
    TrackVersion version;
    version.backendId = "csound";
    version.part.title = title;
    version.part.code = {{"voice", "aL oscili 0.1, iFreq\naR = aL"}};
    for (int i = 0; i < numNotes; ++i)
        version.part.notes.push_back({static_cast<double>(i % 64) * 0.25, 0.25, 48 + i % 24, 0.8});
    return writePreset(makePreset(version, PresetContent::patchAndComposition));
}

struct Rig {
    juce::File file(const juce::String& name) const { return folder.getChildFile(name + ".groovelmpreset"); }
    /// Not with the store, as a different program or the Finder does it.
    void write(const juce::String& name, const std::string& text) const {
        REQUIRE(folder.createDirectory());
        REQUIRE(file(name).replaceWithData(text.data(), text.size()));
    }
    juce::StringArray names() const {
        juce::StringArray names;
        for (const auto& entry : store.list().entries)
            names.add(entry.name);
        return names;
    }
    /// Also the hidden files.
    int numFiles() const { return folder.getNumberOfChildFiles(juce::File::findFiles); }

    TemporaryFolder parent;
    juce::File folder = parent.folder.getChildFile("GrooveLM/Presets"); // it does not exist
    PresetStore store{folder};
};

} // namespace

TEST_CASE("The presets are in the order of their names, and Bass 2 is before Bass 10") { // F3, P3
    Rig rig;
    for (const char* name : {"kick", "Bass 10", "acid", "Bass 2.0", "Bass 2", "Zap"})
        REQUIRE(rig.store.save(name, presetText()));
    CHECK(rig.names() == juce::StringArray{"acid", "Bass 2", "Bass 2.0", "Bass 10", "kick", "Zap"});
}

TEST_CASE("A saved preset comes back, also in a second program") { // F3, P1, P3
    Rig rig;
    const PresetStore other(rig.folder);
    CHECK(rig.store.list().entries.empty()); // no folder
    CHECK(rig.store.list().isComplete);
    const auto text = presetText("Fat bass", 3);
    REQUIRE(rig.store.save("My bass", text));
    CHECK(rig.numFiles() == 1); // no temporary file
    CHECK(rig.file("My bass").loadFileAsString().toStdString() == text);

    const auto listing = other.list();
    REQUIRE(listing.entries.size() == 1);
    CHECK(listing.entries[0].name == "My bass");
    CHECK(listing.entries[0].problem.isEmpty());
    REQUIRE(listing.entries[0].preset != nullptr);
    CHECK(*listing.entries[0].preset == *parsePreset(text).preset);
    CHECK(other.exists("My bass"));

    REQUIRE(rig.file("My bass").deleteFile());
    CHECK(other.list().entries.empty());
}

TEST_CASE("The list also has the presets with the earlier file ending") {
    Rig rig;
    REQUIRE(rig.store.save("New", presetText("bbb")));
    REQUIRE(rig.folder.getChildFile(juce::String("Old") + PresetStore::kOldExtension)
                .replaceWithText(juce::String(presetText("aaa"))));
    const auto listing = rig.store.list();
    REQUIRE(listing.entries.size() == 2);
    CHECK(listing.entries[0].name == "New");
    CHECK(listing.entries[1].name == "Old");
    REQUIRE(listing.entries[1].preset != nullptr);
    CHECK(listing.entries[1].preset->patch->title == "aaa");
}

TEST_CASE("The list always has the present content of a file") { // F3, P3
    Rig rig;
    const PresetStore other(rig.folder);
    const auto titles = [&] { return rig.store.list().entries.at(0).preset->patch->title; };
    REQUIRE(rig.store.save("One", presetText("aaa")));
    CHECK(titles() == "aaa");
    REQUIRE(other.save("One", presetText("bbb"))); // the same size, in the same second
    CHECK(titles() == "bbb");
    REQUIRE(rig.store.save("One", presetText("ccc")));
    CHECK(titles() == "ccc");
    rig.write("One", "{}");
    CHECK(rig.store.list().entries.at(0).preset == nullptr);
    rig.write("One", presetText("ddd"));
    CHECK(titles() == "ddd");
}

TEST_CASE("The second list does not read a file again that did not change") { // F3
    Rig rig;
    REQUIRE(rig.store.save("One", presetText()));
    REQUIRE(rig.store.save("Two", presetText()));
    const auto first = rig.store.list();
    REQUIRE(rig.store.save("Two", presetText("New")));
    const auto second = rig.store.list();
    REQUIRE(second.entries.size() == 2);
    CHECK(second.entries[0].preset == first.entries[0].preset); // the same object
    CHECK(second.entries[1].preset != first.entries[1].preset);
}

TEST_CASE("A file that becomes readable is a preset at the next list") { // F3, P3
    Rig rig;
    REQUIRE(rig.store.save("One", presetText()));
    const auto path = rig.file("One").getFullPathName();
    REQUIRE(::chmod(path.toRawUTF8(), 0) == 0);
    CHECK(rig.store.list().entries.at(0).preset == nullptr);
    REQUIRE(::chmod(path.toRawUTF8(), 0600) == 0);
    CHECK(rig.store.list().entries.at(0).preset != nullptr);
}

TEST_CASE("A name that a file cannot have loses its bad characters") { // F3
    CHECK(PresetStore::legalName("Fat bass") == "Fat bass");
    CHECK(PresetStore::legalName("../x") == "x");
    CHECK(PresetStore::legalName("~x") == "x");
    CHECK(PresetStore::legalName(".x") == "x");
    CHECK(PresetStore::legalName(" ~ . x  ") == "x");
    CHECK(PresetStore::legalName("a/b:c\\d") == "abcd");
    CHECK(PresetStore::legalName("a\nb") == "a b");
    CHECK(PresetStore::legalName("Bass 2.0") == "Bass 2.0");
    CHECK(PresetStore::legalName(juce::String::fromUTF8("Bässe 🎹")) == juce::String::fromUTF8("Bässe 🎹"));
    for (const char* name : {"???", "", "  ", "..", "~", "/"}) {
        CAPTURE(name);
        CHECK(PresetStore::legalName(name).isEmpty());
    }
}

TEST_CASE("Each name gives a file directly in the folder") { // F3
    Rig rig;
    const juce::String name = juce::String::fromUTF8(
        GENERATE("../x", "~x", ".x", "/x", "Bass 2.0", "Bässe 🎹", "x.groovelmpreset"));
    CAPTURE(name);
    REQUIRE(rig.store.save(name, presetText()));
    CHECK(rig.store.exists(name));
    CHECK(rig.names() == juce::StringArray{PresetStore::legalName(name)});
    CHECK(rig.file(PresetStore::legalName(name)).existsAsFile());
    CHECK(rig.parent.folder.getNumberOfChildFiles(juce::File::findFiles, "*") == 0);
}

TEST_CASE("Without a usable name, the store writes nothing") { // F3
    Rig rig;
    const char* name = GENERATE("???", "", "..");
    CHECK_FALSE(rig.store.save(name, presetText()));
    CHECK_FALSE(rig.folder.exists());
}

TEST_CASE("The proposed name is free") { // F3
    Rig rig;
    CHECK(rig.store.freeName("Fat bass") == "Fat bass");
    CHECK(rig.store.freeName("???") == "Track");
    CHECK(rig.store.freeName("~Bass: 2.0") == "Bass 2.0");
    REQUIRE(rig.store.save("Fat bass", presetText()));
    CHECK(rig.store.freeName("Fat bass") == "Fat bass 2");
    rig.write("Fat bass 2", "not a preset"); // its name is not free
    CHECK(rig.store.freeName("Fat bass") == "Fat bass 3");
    REQUIRE(rig.store.save("Track", presetText()));
    CHECK(rig.store.freeName("") == "Track 2");
}

TEST_CASE("Bad files do not stop the use of the others, and each one has a reason") { // F3, P3
    Rig rig;
    REQUIRE(rig.store.save("Good", presetText()));
    rig.write("Bad", "This is not JSON.");
    rig.write("Empty", " ");
    rig.write("Newer", R"({"format":"octet-preset","version":3})");
    rig.write("Session", R"({"format":"octet-session","version":2})");
    rig.write("Too large", presetText() + std::string(kMaxPresetBytes, ' '));
    rig.write("Locked", presetText());
    REQUIRE(::chmod(rig.file("Locked").getFullPathName().toRawUTF8(), 0) == 0);
    const auto listing = rig.store.list();
    juce::StringArray lines;
    for (const auto& entry : listing.entries) {
        CHECK((entry.preset != nullptr) == entry.problem.isEmpty());
        lines.add(entry.name + ": " + entry.problem);
    }
    CHECK(lines == juce::StringArray{
                       "Bad: The JSON text has an error near line 1.",
                       "Empty: The JSON text has an error near line 1.",
                       "Good: ", "Locked: GrooveLM could not read the file.",
                       "Newer: A newer version of GrooveLM made this preset. Update GrooveLM to load it.",
                       "Session: This is not a GrooveLM preset.", "Too large: The preset is too large."});
}

TEST_CASE("A pipe, a device or a bad link in the folder does not stop the list") { // F3, P3
    Rig rig;
    REQUIRE(rig.store.save("Good", presetText()));
    const auto path = [&](const char* name) { return rig.file(name).getFullPathName(); };
    const auto check = [&](const juce::String& name) {
        const auto listing = rig.store.list();
        REQUIRE(listing.entries.size() == 2);
        CHECK(listing.entries[0].name == name);
        CHECK(listing.entries[1].preset != nullptr);
        // If the store reads one of these files, the test must stop here: a pipe never ends.
        REQUIRE(listing.entries[0].problem == "GrooveLM could not read the file.");
        REQUIRE(rig.file(name).deleteFile());
    };
    REQUIRE(::symlink("/dev/null", path("Device").toRawUTF8()) == 0);
    check("Device");
    REQUIRE(::symlink("/dev/zero", path("Endless").toRawUTF8()) == 0);
    check("Endless");
    REQUIRE(::mkfifo(path("A pipe").toRawUTF8(), 0600) == 0);
    check("A pipe");
    REQUIRE(::symlink("missing", path("Bad link").toRawUTF8()) == 0);
    check("Bad link");
}

TEST_CASE("A preset can be a link to a file in a different folder") { // F3
    Rig rig;
    const auto real = rig.parent.folder.getChildFile("Shared/Real.groovelmpreset");
    REQUIRE(real.create().wasOk());
    REQUIRE(rig.folder.createDirectory());
    const auto link = [&](const juce::String& target, const char* name) {
        REQUIRE(::symlink(target.toRawUTF8(), rig.file(name).getFullPathName().toRawUTF8()) == 0);
    };
    link("../../Shared/Real.groovelmpreset", "First"); // relative to the folder of the link
    link("First.groovelmpreset", "Second");
    REQUIRE(rig.store.save("Second", presetText("New")));
    CHECK(rig.file("First").isSymbolicLink());
    CHECK(rig.file("Second").isSymbolicLink());
    CHECK(real.loadFileAsString().toStdString() == presetText("New"));
    CHECK(real.getParentDirectory().getNumberOfChildFiles(juce::File::findFiles) == 1); // nothing temporary
    CHECK(rig.store.list().entries.at(1).preset->patch->title == "New");

    REQUIRE(real.deleteFile()); // for example, on a disk that is not there now
    CHECK(rig.store.exists("First"));
    CHECK(rig.store.freeName("First") == "First 2");
    REQUIRE(real.getParentDirectory().deleteRecursively());
    CHECK_FALSE(rig.store.save("First", presetText()));
    CHECK(rig.file("First").isSymbolicLink());

    link("Circle.groovelmpreset", "Circle"); // the link has no end
    CHECK(rig.store.exists("Circle"));
    CHECK(rig.store.list().entries.at(0).problem == "GrooveLM could not read the file.");
}

TEST_CASE("A folder with the name of a preset is not a preset, and stops the save at once") { // F3
    Rig rig;
    const auto file = rig.file("Fold").getChildFile("file");
    REQUIRE(file.create().wasOk());
    CHECK(rig.store.exists("Fold")); // the name is not free
    CHECK(rig.store.isFolder("Fold"));
    CHECK_FALSE(rig.store.isFolder("Other"));
    const auto start = juce::Time::getMillisecondCounterHiRes();
    CHECK_FALSE(rig.store.save("Fold", presetText()));
    CHECK(juce::Time::getMillisecondCounterHiRes() - start < 300.0); // JUCE would try for 500 ms
    CHECK(file.existsAsFile());
    CHECK(rig.numFiles() == 0);
}

namespace {

constexpr const char* kFolderOfWriter = "OCTET_TEST_PRESET_FOLDER";
constexpr int kNumNotesOfWriter = 300; // more than one block of the disk

/// The names of the 20 presets. The second program writes them again and again.
juce::String nameOfWriter(int save) {
    return "P " + juce::String(save % 20);
}

} // namespace

/// Not a test: the next one starts it in a second program.
TEST_CASE("The writer of the presets", "[.]") {
    const char* folder = std::getenv(kFolderOfWriter);
    REQUIRE(folder != nullptr);
    const PresetStore store(juce::File(juce::String::fromUTF8(folder)));
    for (int i = 0; i < 400; ++i)
        REQUIRE(store.save(nameOfWriter(i), presetText("Save " + std::to_string(i), kNumNotesOfWriter)));
}

TEST_CASE("Two programs use the same folder at the same time") { // F3, P3
    Rig rig;
    const auto program = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    REQUIRE(::setenv(kFolderOfWriter, rig.folder.getFullPathName().toRawUTF8(), 1) == 0);
    juce::ChildProcess writer;
    const bool isStarted = writer.start(juce::StringArray{program, "The writer of the presets"});
    ::unsetenv(kFolderOfWriter);
    REQUIRE(isStarted);
    int lists = 0;
    int badEntries = 0;
    const auto end = juce::Time::getMillisecondCounter() + 30000;
    while (writer.isRunning() && juce::Time::getMillisecondCounter() < end) {
        const auto listing = rig.store.list();
        lists += listing.entries.empty() ? 0 : 1;
        for (const auto& entry : listing.entries) // no half file and no temporary file
            badEntries += entry.preset == nullptr ? 1 : 0;
        REQUIRE(rig.store.save("Mine", presetText()));
    }
    INFO(writer.readAllProcessOutput());
    REQUIRE(writer.getExitCode() == 0);
    CHECK(lists > 0);
    CHECK(badEntries == 0);
    const auto listing = rig.store.list();
    REQUIRE(listing.entries.size() == 21);
    CHECK(rig.numFiles() == 21);
    CHECK(listing.entries[0].name == "Mine");
    for (std::size_t i = 1; i < listing.entries.size(); ++i) // the last content of each one
        CHECK(listing.entries[i].preset->patch->title == "Save " + std::to_string(379 + i));
}

TEST_CASE("Hidden files, folders and other files are not presets") { // F3
    Rig rig;
    REQUIRE(rig.store.save("Good", presetText()));
    rig.write(".Good_temp12ab", presetText()); // a different program writes it at this moment
    REQUIRE(rig.file("A folder").createDirectory());
    REQUIRE(rig.folder.getChildFile("Sub/Deep.groovelmpreset").create().wasOk());
    REQUIRE(rig.folder.getChildFile("Notes.txt").create().wasOk());
    CHECK(rig.names() == juce::StringArray{"Good"});
    CHECK(rig.store.freeName("A folder") == "A folder 2");
}

TEST_CASE("The list has the first 500 files and tells if there are more") { // F3
    Rig rig;
    for (std::size_t i = 1; i <= PresetStore::kMaxFiles; ++i)
        rig.write("P " + juce::String(static_cast<int>(i)), "{}");
    CHECK(rig.store.list().isComplete);
    CHECK(rig.store.list().entries.size() == PresetStore::kMaxFiles);
    rig.write("P 501", "{}");
    const auto listing = rig.store.list();
    CHECK_FALSE(listing.isComplete);
    REQUIRE(listing.entries.size() == PresetStore::kMaxFiles);
    CHECK(listing.entries.back().name == "P 500");
}

TEST_CASE("A write that fails tells it and keeps the old file") { // F3
    Rig rig;
    const auto old = presetText("Old");
    REQUIRE(rig.store.save("Bass", old));
    const auto next = presetText("New", GENERATE(30, 400)); // JUCE writes a small text late, with no result
    SECTION("the folder has no write permission") {
        REQUIRE(::geteuid() != 0); // it does not count for root
        REQUIRE(::chmod(rig.folder.getFullPathName().toRawUTF8(), 0500) == 0);
        CHECK_FALSE(rig.store.save("Bass", next));
        CHECK_FALSE(rig.store.save("Other", next));
        REQUIRE(::chmod(rig.folder.getFullPathName().toRawUTF8(), 0700) == 0);
    }
    SECTION("the disk becomes full during the write") {
        const FileSizeLimit limit(1000);
        REQUIRE(next.size() > 1000);
        CHECK_FALSE(rig.store.save("Bass", next));
        CHECK_FALSE(rig.store.save("Other", next));
    }
    CHECK(rig.file("Bass").loadFileAsString().toStdString() == old);
    CHECK(rig.numFiles() == 1); // no part of a file stays
    REQUIRE(rig.store.save("Bass", next));
    CHECK(rig.file("Bass").loadFileAsString().toStdString() == next);
}

TEST_CASE("Without the permission to make the folder, a save fails") { // F3
    const TemporaryFolder parent;
    const auto file = parent.folder.getChildFile("Presets");
    REQUIRE(file.create().wasOk()); // a file has the name of the folder
    const PresetStore store(file);
    CHECK_FALSE(store.save("Bass", presetText()));
    CHECK(store.list().entries.empty());
}
