// Session files and the host project state use the same JSON text (D4, H6).
#pragma once
#include "octet/core/Model.h"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace octet {

/// Version 2 added the length of each track, the step settings and the notes of the model. Version 3 added
/// the parts with 16 knobs (F7).
inline constexpr int kSessionFormatVersion = 3;
inline constexpr std::size_t kMaxSessionTextBytes = 64'000'000; // loadSession() refuses a longer text

struct SessionLoadResult {
    std::optional<Session> session;
    std::string error;
};

std::string saveSession(const Session&);
/// Never throws. Limits all values to their ranges and repairs duplicate slots and ids. Fails if the text is
/// not JSON, is not a GrooveLM session, or has a format version that is newer than kSessionFormatVersion. A
/// session of version 1 or 2 sounds the same as in the GrooveLM that wrote it.
/// An unknown backendId is not an error (S5).
SessionLoadResult loadSession(std::string_view text);

} // namespace octet
