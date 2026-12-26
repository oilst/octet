// Where the plugin and the companion app meet: a Unix domain socket that only the same user can open.
#pragma once
#include <string>

namespace octet {

/// ~/Library/Application Support/GrooveLM/companion-2.sock in the real home folder of the user, also if the
/// host runs in a sandbox and has a different home folder. The number is the version of the protocol. So an
/// older companion app that still runs does not stop a new GrooveLM app, which then starts its own server
/// (M2).
std::string defaultCompanionSocket();

/// The path of an installed agent tool that GrooveLM can use, or an empty text (M4). It only looks for files.
std::string findInstalledAgentTool();

} // namespace octet
