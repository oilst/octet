// The preset files of the user, in one folder for the app and all plugins (F3). Only on the message thread.
#pragma once
#include "octet/core/Preset.h"
#include <filesystem>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace octet {

class PresetStore {
public:
    static constexpr const char* kExtension = ".groovelmpreset";
    /// From the earlier name of the app. The list also shows these files, but save() does not write them.
    static constexpr const char* kOldExtension = ".octetpreset";
    static constexpr std::size_t kMaxFiles = 500;

    explicit PresetStore(juce::File folder);
    /// The folder "Presets" next to the settings of the model.
    static juce::File defaultFolder();

    struct Entry {
        juce::String name;                    // of the file, without the extension
        std::shared_ptr<const Preset> preset; // null if GrooveLM cannot use the file
        juce::String problem;                 // for the user, set if preset is null
    };
    struct Listing {
        std::vector<Entry> entries; // "Bass 2" is before "Bass 10"
        bool isComplete = true;     // false if the folder has more than kMaxFiles presets
    };
    /// Looks at the folder again, because a different program can change it. Without a folder, it is empty.
    Listing list() const;

    /// The part of the text that can be a file name. Empty if nothing is left.
    static juce::String legalName(const juce::String& name);
    /// The title, or the title with the next number if this name exists.
    juce::String freeName(const juce::String& title) const;
    /// Also for a folder, and for a link without its file.
    bool exists(const juce::String& name) const;
    /// True if a folder has the name of the file. Such a preset cannot be written.
    bool isFolder(const juce::String& name) const;
    /// Writes a new file or replaces the file with this name. If it is a link, the link stays and its file
    /// gets the preset. After a failure, the old file is still there.
    bool save(const juce::String& name, const std::string& text) const;
    void showInFinder() const;

private:
    /// A file that did not change has the same stamp.
    struct Stamp {
        std::filesystem::file_time_type time;
        juce::int64 size = 0;
        bool operator==(const Stamp&) const = default;
    };
    struct Known {
        Stamp stamp;
        Entry entry;
    };
    static Stamp stampOf(const juce::File&);
    static Entry read(const juce::File&, const Stamp&);
    juce::File fileFor(const juce::String& name) const;

    const juce::File folder_;
    /// The files of the last list() by their path. 500 files of 20 KB need about 90 ms without it.
    mutable std::map<juce::String, Known> known_;
};

} // namespace octet
