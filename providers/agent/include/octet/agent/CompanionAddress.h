// Where the plugin and the companion app meet: a Unix domain socket that only the same user can open.
#pragma once
#include <string>

namespace octet {

/// ~/Library/Application Support/Octet/companion.sock in the real home folder of the user, also if the host
/// runs in a sandbox and has a different home folder.
std::string defaultCompanionSocket();

/// The path of an installed agent tool that Octet can use, or an empty text (M4). It only looks for files.
std::string findInstalledAgentTool();

} // namespace octet
