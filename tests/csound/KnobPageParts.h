// The five parts with 16 knobs in tests/csound/knob-pages (F7).
#pragma once
#include "CsoundTestSupport.h"
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace octet::test {

inline Part readKnobPagePart(const std::string& name) {
    const std::string path = std::string(OCTET_SOURCE_DIR) + "/tests/csound/knob-pages/" + name + ".json";
    std::ifstream file(path);
    if (!file)
        throw std::runtime_error("The file is missing: " + path);
    const auto json = nlohmann::json::parse(file);
    Part part;
    part.title = json.at("title");
    part.pitched = json.at("pitched");
    part.code = {{"voice", json.at("voice")}, {"fx", json.at("fx")}};
    double end = 0.0;
    for (const auto& note : json.at("notes")) {
        part.notes.push_back({note.at("t"), note.at("dur"), note.at("note"), note.at("vel")});
        end = std::max(end, part.notes.back().start + part.notes.back().duration);
    }
    part.bars = static_cast<int>(std::ceil(end / kBeatsPerBar));
    part.steps = part.bars * kStepsPerBar;
    part.knobs = KnobList(static_cast<int>(json.at("knobs").size()));
    std::size_t index = 0;
    for (const auto& knob : json.at("knobs"))
        part.knobs[index++] = {knob.at("label"), knob.at("min"),  knob.at("max"),
                               knob.at("value"), knob.at("value"), knob.at("unit")};
    return part;
}

inline const std::vector<Part>& knobPageParts() {
    static const std::vector<Part> parts = {readKnobPagePart("bass"), readKnobPagePart("drums"),
                                            readKnobPagePart("glide"), readKnobPagePart("pad"),
                                            readKnobPagePart("pluck")};
    return parts;
}

/// A part with 16 knobs from 0 to 1.
inline Part makeTestPart16(std::string voice, std::string fx = "") {
    Part part = makeTestPart(std::move(voice), std::move(fx));
    part.knobs = KnobList(kKnobCount);
    for (Knob& knob : part.knobs)
        knob = testKnob(0, 1, 0.5);
    return part;
}

} // namespace octet::test
