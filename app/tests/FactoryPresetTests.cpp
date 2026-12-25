// The factory library (F3): each file must be complete. PresetViewTests.cpp loads one with the menu.
#include "plugin/FactoryPresets.h"
#include <catch2/catch_test_macros.hpp>

using namespace octet;

TEST_CASE("Each preset of the factory library has a sound, notes and a prompt") { // F3
    int count = 0;
    for (const FactoryGroup& group : factoryPresets()) {
        CHECK(group.name.isNotEmpty());
        for (const auto& entry : group.entries) {
            CAPTURE(entry.name, entry.problem);
            REQUIRE(entry.preset != nullptr);
            REQUIRE((entry.preset->patch && entry.preset->composition));
            CHECK(entry.preset->patch->backendId == "csound");
            CHECK(entry.name == juce::String(entry.preset->patch->title));
            CHECK_FALSE(entry.preset->patch->prompt.empty());
            ++count;
        }
    }
    CHECK(count == 18);
}
