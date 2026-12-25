#include "program_search.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <crt_externs.h>
#include <cstdlib>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace octet::agent {
namespace {

constexpr std::size_t kMaxUserEntryBytes = 1024 * 1024;

/// Without duplicates. Ignores relative entries of PATH, because they depend on the current folder.
std::vector<std::string> toolFolders() {
    std::vector<std::string> folders;
    const auto add = [&](std::string folder) {
        const bool isKnown = std::find(folders.begin(), folders.end(), folder) != folders.end();
        if (!folder.empty() && folder.front() == '/' && !isKnown)
            folders.push_back(std::move(folder));
    };
    if (const std::string home = homeFolder(); !home.empty())
        add(home + "/.local/bin");
    add("/opt/homebrew/bin");
    add("/usr/local/bin");
    const char* path = std::getenv("PATH");
    std::string_view rest = path != nullptr ? path : "";
    while (!rest.empty()) {
        const std::size_t end = rest.find(':');
        add(std::string(rest.substr(0, end)));
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    }
    for (const char* folder : {"/usr/bin", "/bin", "/usr/sbin", "/sbin"})
        add(folder);
    return folders;
}

bool isExecutableFile(const std::string& path) {
    struct stat info{};
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && ::access(path.c_str(), X_OK) == 0;
}

/// The tool must use the sign-in of the user, not a key that is in the environment by chance (M2: without a
/// key). AGY_ADC_AUTH stays: it is not a key, and a user sets it on purpose to select a different sign-in.
/// The DYLD_ variables load code into each child process.
bool isRemoved(std::string_view entry) {
    constexpr std::array<std::string_view, 5> removed = {
        "ANTHROPIC_API_KEY=", "GEMINI_API_KEY=", "GOOGLE_API_KEY=", "DYLD_", "PATH="};
    return std::any_of(removed.begin(), removed.end(),
                       [&](std::string_view start) { return entry.starts_with(start); });
}

} // namespace

std::string homeFolder() {
    std::vector<char> buffer(4096);
    passwd entry{};
    passwd* found = nullptr;
    int error = ERANGE;
    while (error == ERANGE && buffer.size() <= kMaxUserEntryBytes) {
        error = ::getpwuid_r(::getuid(), &entry, buffer.data(), buffer.size(), &found);
        if (error == ERANGE)
            buffer.resize(buffer.size() * 2);
    }
    const bool isUsable = error == 0 && found != nullptr && entry.pw_dir != nullptr;
    return isUsable ? std::string(entry.pw_dir) : std::string();
}

std::string findProgram(std::string_view name) {
    for (const std::string& folder : toolFolders())
        if (std::string path = folder + "/" + std::string(name); isExecutableFile(path))
            return path;
    return {};
}

std::vector<std::string> childEnvironment() {
    std::vector<std::string> entries;
    for (char** entry = *_NSGetEnviron(); entry != nullptr && *entry != nullptr; ++entry)
        if (!isRemoved(*entry))
            entries.emplace_back(*entry);
    std::string path = "PATH=";
    for (const std::string& folder : toolFolders())
        path += (path.back() == '=' ? "" : ":") + folder;
    entries.push_back(std::move(path));
    return entries;
}

} // namespace octet::agent
