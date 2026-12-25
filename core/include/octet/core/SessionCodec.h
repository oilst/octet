// Session files and the host project state use the same JSON text (D4, H6).
#pragma once
#include "octet/core/Model.h"
#include <optional>
#include <string>
#include <string_view>

namespace octet {

inline constexpr int kSessionFormatVersion = 1;

struct SessionLoadResult {
    std::optional<Session> session;
    std::string error;
};

std::string saveSession(const Session&);
/// Never throws. Limits all values to their ranges and repairs duplicate slots and ids. Fails if the text is
/// not JSON, is not an Octet session, or has a format version that is newer than kSessionFormatVersion.
/// An unknown backendId is not an error (S5).
SessionLoadResult loadSession(std::string_view text);

} // namespace octet
