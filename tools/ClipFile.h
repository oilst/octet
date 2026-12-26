// Reads the clip for a measurement with audio (F5). The app has its own reader for all formats.
#pragma once
#include "octet/core/AudioReference.h"
#include <filesystem>

namespace octet {

/// Reads and measures the first 30 seconds of a WAV file with 44.1 kHz, for example of octet_render. The
/// samples have 16 or 24 bits, or they are float numbers with 32 bits. The result has a clip and no path and
/// no name. Throws std::runtime_error.
AudioResult readClipFile(const std::filesystem::path&);

} // namespace octet
