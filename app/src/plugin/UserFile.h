// The text files of the user: sessions, presets and settings. A write that fails keeps the old file, and a read
// never waits or uses memory without a limit.
#pragma once
#include <juce_core/juce_core.h>
#include <optional>
#include <string>

namespace octet {

/// Writes a new file or replaces it. If the file is a link, the link stays and the file at its end gets the
/// text. After a failure, also on a full disk, the old file is still there.
bool replaceUserFile(const juce::File&, const std::string& text);

/// Reads `maxBytes` + 1 bytes at most, so the caller can find that a file is too large. No value for an error of
/// the disk, and for a folder, a pipe and a device.
std::optional<std::string> readUserFile(const juce::File&, std::size_t maxBytes);

} // namespace octet
