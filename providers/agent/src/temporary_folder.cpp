#include "temporary_folder.h"
#include "posix_io.h"
#include <cerrno>
#include <charconv>
#include <csignal>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace octet::agent {
namespace {

constexpr std::string_view kPrefix = "octet-companion-";
constexpr std::size_t kRandomLength = 6;

/// The process that made the folder, or 0 if the name is not from a TemporaryFolder.
pid_t readProcess(std::string_view name) {
    if (!name.starts_with(kPrefix))
        return 0;
    name.remove_prefix(kPrefix.size());
    pid_t process = 0;
    const char* const end = name.data() + name.size();
    const auto [rest, error] = std::from_chars(name.data(), end, process);
    const bool isComplete = error == std::errc() && rest != end && *rest == '-' &&
                            static_cast<std::size_t>(end - rest) == 1 + kRandomLength;
    return isComplete && process > 0 ? process : 0;
}

bool isRunning(pid_t process) {
    return ::kill(process, 0) == 0 || errno != ESRCH;
}

/// False for a link, so that nobody can lead the function to a different folder.
bool isFolderOfUser(const std::filesystem::path& path) {
    struct stat info{};
    return ::lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == ::geteuid();
}

} // namespace

TemporaryFolder::TemporaryFolder()
    : path_(std::filesystem::temp_directory_path() /
            (std::string(kPrefix) + std::to_string(::getpid()) + "-" + std::string(kRandomLength, 'X'))) {
    if (::mkdtemp(path_.data()) == nullptr)
        throwError("mkdtemp");
}

TemporaryFolder::~TemporaryFolder() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

std::string TemporaryFolder::makeFolder(const char* name) const {
    std::filesystem::create_directory(file(name));
    return file(name);
}

void removeOldFolders(const std::filesystem::path& parent) {
    std::error_code error;
    std::vector<std::filesystem::path> old; // a removal during the loop can disturb the iterator
    for (std::filesystem::directory_iterator entry(parent, error), end; !error && entry != end;
         entry.increment(error)) {
        const pid_t process = readProcess(entry->path().filename().native());
        if (process != 0 && !isRunning(process) && isFolderOfUser(entry->path()))
            old.push_back(entry->path());
    }
    for (const auto& path : old)
        std::filesystem::remove_all(path, error);
}

} // namespace octet::agent
