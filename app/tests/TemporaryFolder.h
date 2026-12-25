// A folder for the files of one test. It disappears with the object.
#pragma once
#include <catch2/catch_test_macros.hpp>
#include <juce_core/juce_core.h>

namespace octet::test {

struct TemporaryFolder {
    /// The name is unique, because CTest runs many programs at the same time.
    TemporaryFolder()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("octet-test-" + juce::Uuid().toString())) {
        REQUIRE(folder.createDirectory());
    }
    ~TemporaryFolder() { folder.deleteRecursively(); }
    juce::File folder;
};

} // namespace octet::test
