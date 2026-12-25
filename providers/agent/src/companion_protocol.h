// The messages between the provider and the server in the companion app or in the standalone app. Each
// connection has one request and one answer. Each of them is one line of JSON. The client closes the
// connection to cancel its request.
#pragma once
#include "octet/core/ModelProvider.h"
#include <cstddef>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet::agent {

using Json = nlohmann::json;

/// Change it if an older plugin or an older companion cannot understand the messages.
inline constexpr int kProtocolVersion = 1;
inline constexpr std::size_t kMaxRequestBytes = 512 * 1024;
inline constexpr std::size_t kMaxReplyBytes = 4 * 1024 * 1024;

/// The tool of this version. The plugin shows the name before the companion tells its own.
inline constexpr const char* kDefaultToolName = "Antigravity";
inline constexpr const char* kCancelledMessage = "The request was cancelled.";

/// Returns an empty optional if the text is not JSON. Drops values below a depth that no message uses,
/// because hostile text could otherwise use the complete stack later.
std::optional<Json> parseJson(std::string_view text);
/// The member, or a null value if `object` is not an object or does not have it.
const Json& member(const Json& object, const char* key);
/// Empty if the member is not a text.
std::string readText(const Json& object, const char* key);
/// One line, always valid UTF-8.
std::string toLine(const Json& value);

struct Request {
    enum class Kind { status, run };
    Kind kind = Kind::status;
    /// For a status request: the companion looks for the tool again before it answers.
    bool isNewLook = false;
    /// For a new look: the user asked for it, so it also ends a limit that the companion remembers.
    bool isUserCheck = false;
    ModelRequest model; // for a run request
};

struct ToolReport {
    std::string name;
    bool isInstalled = false;
    ConnectionStatus status;
    std::vector<ModelChoice> models;
};

struct Reply {
    /// Why the companion did not do the request. If it is not empty, there are no other values.
    std::string error;
    ToolReport tool;
    ModelAnswer answer; // for a run request
};

/// The write functions return a text with a line end. The read functions return an empty text, or the
/// reason why the message is not usable, for the user.
std::string writeRequest(const Request&);
std::string readRequest(std::string_view line, Request&);
std::string writeReply(const Reply&);
std::string readReply(std::string_view line, Reply&);

} // namespace octet::agent
