#include "plugin/UserFile.h"
#include <filesystem>

namespace octet {
namespace {

constexpr int kMaxLinks = 32; // as macOS. Two links can point to each other

/// False for a pipe, a device and a link to one. A read of them can wait or give data without an end.
bool isRegularFile(const juce::File& file) {
    std::error_code ignored;
    return std::filesystem::is_regular_file(file.getFullPathName().toStdString(), ignored);
}

/// The file at the end of the links.
juce::File targetOf(juce::File file) {
    for (int i = 0; i < kMaxLinks && file.isSymbolicLink(); ++i)
        file = file.getLinkedTarget();
    return file;
}

} // namespace

/// As File::replaceWithData(), so no program sees a half file. But JUCE does not report a short write, for
/// example on a full disk, so this looks at the size before the new file replaces the old one.
bool replaceUserFile(const juce::File& file, const std::string& text) {
    const juce::TemporaryFile temporary(targetOf(file), juce::TemporaryFile::useHiddenFile);
    const auto& written = temporary.getFile();
    return written.appendData(text.data(), text.size()) &&
           written.getSize() == static_cast<juce::int64>(text.size()) &&
           temporary.overwriteTargetFileWithTemporary();
}

std::optional<std::string> readUserFile(const juce::File& file, std::size_t maxBytes) {
    if (!isRegularFile(file))
        return std::nullopt;
    juce::FileInputStream stream(file);
    juce::MemoryBlock data;
    stream.readIntoMemoryBlock(data, static_cast<ssize_t>(maxBytes + 1));
    if (!stream.getStatus().wasOk())
        return std::nullopt;
    return std::string(static_cast<const char*>(data.getData()), data.getSize());
}

} // namespace octet
