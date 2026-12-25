// The JSON answer format of the model, also used for parts that the user pastes by hand (G4, phase 1).
#pragma once
#include "octet/core/Model.h"
#include <optional>
#include <string>
#include <string_view>

namespace octet {

struct PartImportOptions {
    int defaultBars = 4;
    Scale defaultScale;
    /// Knobs of the current version. Each locked knob replaces the knob of the new part at that position
    /// (K4).
    std::optional<std::array<Knob, kKnobCount>> currentKnobs;
};

struct PartImportResult {
    std::optional<Part> part;
    std::string error;    // set if part is empty
    std::string prompt;   // the optional "prompt" member of a pasted track
    int removedNotes = 0; // good notes that start after the last bar of the part
    bool hasTooManyNotes =
        false; // the text has more than 400 notes; the part has only notes of the first 400
};

/// Reads
/// {"title","pitched","voice","fx","notes":[{"t","dur","note","vel"}],"knobs":[{"label","min","max","value","unit"}]}.
/// Text before the first '{' and after the last '}' is ignored. Optional members: "title", "fx", "bars",
/// "key": {"root": 0..11, "mode": "minor"}, "off": [steps], "gain", "prompt", and "unit" and "def" in a knob.
/// Without "bars", the part gets the lowest number of bars that contains all notes before beat 32, but not
/// less than defaultBars. Strings and lists are limited in length, numbers to their ranges, and bad notes are
/// removed. The function never throws. It fails with a message if there is no JSON object, no voice code or
/// no usable note, if "pitched" is not true or false, or if "knobs" is not a list of four complete knobs.
PartImportResult parsePart(std::string_view text, const PartImportOptions& = {});

/// Writes the same format, so parsePart(writePart(p, prompt)) gives an equal part.
std::string writePart(const Part&, std::string_view prompt);

} // namespace octet
