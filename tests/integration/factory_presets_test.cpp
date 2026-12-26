// The factory library (F3). app/tests/FactoryPresetTests.cpp examines the names and the groups.
#include "AllocationWatch.h" // OCTET_SANITIZER
#include "octet/core/Backend.h"
#include "octet/core/Preset.h"
#include "octet/csound/CsoundBackend.h"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace octet;

TEST_CASE("Each preset of the factory library passes the check, and each knob changes the sound") { // F3, P2
    const auto backend = makeCsoundBackend();
    int count = 0;
    for (const auto& file : std::filesystem::directory_iterator(OCTET_SOURCE_DIR "/app/factory")) {
        if (file.path().extension() != ".groovelmpreset")
            continue;
        CAPTURE(file.path().filename().string());
        std::ifstream stream(file.path(), std::ios::binary);
        std::ostringstream text;
        text << stream.rdbuf();
        const auto loaded = parsePreset(text.str());
        INFO(loaded.error);
        REQUIRE(loaded.preset);
        const Part part = joinPreset(*loaded.preset, nullptr, Scale{}).version.part;
        const CheckResult result = backend->check({part, 120.0, 48000.0, nullptr});
        INFO(result.error);
        ++count;
#ifdef OCTET_SANITIZER
        // Code with a sanitizer is more than ten times slower, so the check can refuse the load of a part.
        if (result.error.find("too much processor time") != std::string::npos)
            continue;
#endif
        REQUIRE(result.ok);
        for (std::size_t knob = 0; knob < part.knobs.size(); ++knob) {
            CAPTURE(part.knobs[knob].label);
            CHECK(result.knobEffects[knob] == KnobEffect::audible);
        }
    }
    CHECK(count == 18);
}
