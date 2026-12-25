#include "plugin/PresetStore.h"
#include <algorithm>
#include <utility>

namespace octet {
namespace {

constexpr const char* kNotReadable = "Octet could not read the file.";
constexpr int kMaxLinks = 32; // as macOS. Two links can point to each other

std::filesystem::path pathOf(const juce::File& file) {
    return file.getFullPathName().toStdString();
}

/// False for a pipe, a device and a link to one. A read of them can wait or give data without an end.
bool isRegularFile(const juce::File& file) {
    std::error_code ignored;
    return std::filesystem::is_regular_file(pathOf(file), ignored);
}

/// The file at the end of the links.
juce::File targetOf(juce::File file) {
    for (int i = 0; i < kMaxLinks && file.isSymbolicLink(); ++i)
        file = file.getLinkedTarget();
    return file;
}

} // namespace

PresetStore::PresetStore(juce::File folder) : folder_(std::move(folder)) {}

juce::File PresetStore::defaultFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support/Octet/Presets");
}

PresetStore::Stamp PresetStore::stampOf(const juce::File& file) {
    std::error_code ignored; // read() finds the problem
    return {std::filesystem::last_write_time(pathOf(file), ignored), file.getSize()};
}

PresetStore::Entry PresetStore::read(const juce::File& file, const Stamp& stamp) {
    Entry entry{file.getFileNameWithoutExtension(), nullptr, {}};
    if (stamp.size > static_cast<juce::int64>(kMaxPresetBytes)) {
        entry.problem = "The preset is too large.";
        return entry;
    }
    juce::MemoryBlock data;
    bool isRead = false;
    if (isRegularFile(file)) {
        juce::FileInputStream stream(file);
        // The file can grow after the look at its size. parsePreset() refuses the byte after the limit.
        stream.readIntoMemoryBlock(data, static_cast<ssize_t>(kMaxPresetBytes + 1));
        isRead = stream.getStatus().wasOk();
    }
    if (!isRead) {
        entry.problem = kNotReadable;
        return entry;
    }
    auto result = parsePreset({static_cast<const char*>(data.getData()), data.getSize()});
    if (result.preset)
        entry.preset = std::make_shared<const Preset>(std::move(*result.preset));
    else
        entry.problem = juce::String::fromUTF8(result.error.c_str());
    return entry;
}

PresetStore::Listing PresetStore::list() const {
    auto files = folder_.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                        juce::String("*") + kExtension);
    // JUCE does not find that a temporary file is hidden if a different program removes it at this moment.
    files.removeIf([](const juce::File& file) { return file.getFileName().startsWithChar('.'); });
    // The names come from the disk. A stable sort is safe if compareNatural() does not agree with itself.
    std::stable_sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
    });
    Listing listing;
    std::map<juce::String, Known> known;
    for (const auto& file : files) {
        if (listing.entries.size() == kMaxFiles) {
            listing.isComplete = false;
            break;
        }
        const auto stamp = stampOf(file); // before the read, so a change during the read is not lost
        const auto found = known_.find(file.getFullPathName());
        const bool isSame = found != known_.end() && found->second.stamp == stamp;
        listing.entries.push_back(isSame ? found->second.entry : read(file, stamp));
        // A new permission does not change the stamp, so the next list() tries such a file again.
        if (listing.entries.back().problem != kNotReadable)
            known.emplace(file.getFullPathName(), Known{stamp, listing.entries.back()});
    }
    known_ = std::move(known);
    return listing;
}

juce::String PresetStore::legalName(const juce::String& name) {
    juce::String text;
    for (const auto character : name)
        text << (character < ' ' ? juce::String(" ") : juce::String::charToString(character));
    // A name with "." at its start is hidden. File::getChildFile() reads "~" at the start as a home folder.
    return juce::File::createLegalFileName(text).trimCharactersAtStart(" .~").trimCharactersAtEnd(" ");
}

juce::String PresetStore::freeName(const juce::String& title) const {
    const auto legal = legalName(title);
    const auto first = legal.isEmpty() ? juce::String("Track") : legal;
    auto name = first;
    for (int number = 2; exists(name); ++number)
        name = first + " " + juce::String(number);
    return name;
}

/// Not withFileExtension(), because it cuts a name such as "Bass 2.0".
juce::File PresetStore::fileFor(const juce::String& name) const {
    return folder_.getChildFile(legalName(name) + kExtension);
}

bool PresetStore::exists(const juce::String& name) const {
    const auto file = fileFor(name);
    return file.exists() || file.isSymbolicLink();
}

bool PresetStore::isFolder(const juce::String& name) const {
    return fileFor(name).isDirectory();
}

/// As File::replaceWithData(), so no program sees a half file. But JUCE does not report a short write, for
/// example on a full disk, so this looks at the size before the new file replaces the old one.
bool PresetStore::save(const juce::String& name, const std::string& text) const {
    if (legalName(name).isEmpty() || isFolder(name) || !folder_.createDirectory())
        return false;
    const juce::TemporaryFile temporary(targetOf(fileFor(name)), juce::TemporaryFile::useHiddenFile);
    const auto& written = temporary.getFile();
    return written.appendData(text.data(), text.size()) &&
           written.getSize() == static_cast<juce::int64>(text.size()) &&
           temporary.overwriteTargetFileWithTemporary();
}

void PresetStore::showInFinder() const {
    if (folder_.createDirectory())
        folder_.startAsProcess();
}

} // namespace octet
