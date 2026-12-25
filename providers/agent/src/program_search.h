// Where the command line tools of the user are, and the environment that they get.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace octet::agent {

/// The home folder from the user database, or an empty text. It is not HOME or NSHomeDirectory: a host in a
/// sandbox has a different home folder there, and the plugin would not find the companion or the tool.
std::string homeFolder();
/// The path of an executable file, or an empty text. An app that starts from the Finder has a short PATH, so
/// the function also looks in the usual folders for tools.
std::string findProgram(std::string_view name);
/// Entries as in `environ`. PATH has the folders of the search.
std::vector<std::string> childEnvironment();

} // namespace octet::agent
