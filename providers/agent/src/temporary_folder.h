// The folders in which the companion starts the tool.
#pragma once
#include <filesystem>
#include <string>

namespace octet::agent {

/// A new folder that only this user can open. It disappears with the object. Its name has the number of this
/// process, so that a later companion can find the folders of one that did not end normally.
class TemporaryFolder {
public:
    TemporaryFolder(); // throws std::system_error
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
    ~TemporaryFolder();

    std::string file(const char* name) const { return path_ + "/" + name; }
    std::string makeFolder(const char* name) const;

private:
    std::string path_;
};

/// Removes the folders in `parent` that a TemporaryFolder of this user made, if their process does not run.
void removeOldFolders(const std::filesystem::path& parent);

} // namespace octet::agent
