// A home folder for a test program that loads a built plugin. The plugin has its real parts, so without this
// folder it would read the settings of the user, and the result would depend on them.
#pragma once
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>

namespace octet::test {

/// Make it before the plugin loads. It disappears with the object.
class PrivateHome {
public:
    /// `settings` is the content of model.json.
    explicit PrivateHome(const std::string& settings) {
        std::array<char, 32> name{"/tmp/octet-home-XXXXXX"};
        if (::mkdtemp(name.data()) == nullptr)
            throw std::runtime_error("mkdtemp failed");
        path_ = name.data();
        const auto folder = path_ / "Library/Application Support/GrooveLM";
        std::filesystem::create_directories(folder);
        std::ofstream(folder / "model.json") << settings;
        ::setenv("HOME", path_.c_str(), 1);
        ::setenv("CFFIXED_USER_HOME", path_.c_str(), 1);
    }
    PrivateHome(const PrivateHome&) = delete;
    PrivateHome& operator=(const PrivateHome&) = delete;
    ~PrivateHome() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

private:
    std::filesystem::path path_;
};

/// The user works without a model, but saved a key for one of the two APIs. The other one then has an empty
/// text. With visible symbols, the plugin got this text from the JUCE code of the host and freed it, which
/// stopped the host.
inline constexpr const char* kSettingsWithOneKey =
    R"({"setUp":true,"provider":"none","keyRevisions":{"openrouter":"0123456789abcdef"}})";

} // namespace octet::test
