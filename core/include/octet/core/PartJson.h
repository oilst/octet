// The JSON answer format of the model, also used for parts that the user pastes by hand (G4, phase 1).
#pragma once
#include "octet/core/Model.h"
#include <optional>
#include <string>
#include <string_view>

namespace octet {

/// What the list "notes" of the text means.
enum class NotesRule {
    required,   // the part needs a note that plays
    emptyKeeps, // an empty list keeps the notes that the track has (F4)
    ignored     // the track keeps its notes, also if the text has a list (F4, "Keep composition")
};

struct PartImportOptions {
    int defaultBars = 4;
    Scale defaultScale;
    /// Knobs of the current version. Each locked knob replaces the knob of the new part at that position
    /// (K4), but only if both have the same number of knobs (F7).
    std::optional<KnobList> currentKnobs;
    /// False for an answer of a model: the length and the step settings belong to the user. GrooveLM then
    /// ignores "steps" and "stepSettings", and the part has 4 bars at most. The answer also must have 16
    /// knobs (F7).
    bool acceptsSteps = true;
    NotesRule notes = NotesRule::required;
    /// True if the model adapts a part that plays more than 4 bars. Only an old session has such a part. The
    /// new part then always has 8 bars, so that no note goes away.
    bool hasLegacyBars = false;
};

struct PartImportResult {
    std::optional<Part> part;
    std::string error;    // set if part is empty
    std::string prompt;   // the optional "prompt" member of a pasted track
    int removedNotes = 0; // good notes that the part cannot have, because they start too late
    int lastBar = 4;      // the part has no notes after this bar, counted from 1
    bool hasTooManyNotes =
        false; // the text has more than 400 notes; the part has only notes of the first 400
    /// The caller must give the part the notes that the track has. Part::notes is then empty (see NotesRule).
    bool keepsNotes = false;
};

/// Reads
/// {"title","pitched","voice","fx","notes":[{"t","dur","note","vel"}],"knobs":[{"label","min","max","value","unit"}]}.
/// "knobs" is a list of 4 or 16 knobs, or an object with the four knob pages "texture", "shape", "effects"
/// and "filter", each with the knobs "knob1" to "knob4" (F7).
/// Text before the first '{' and after the last '}' is ignored. Optional members: "title", "fx", "bars",
/// "key": {"root": 0..11, "mode": "minor"}, "steps", "off": [steps], "stepSettings", "gain", "prompt", and
/// "unit" and "def" in a knob. Without "bars", the part gets the lowest number of bars up to 4 that contains
/// all notes before beat 16, but not less than defaultBars. With "steps", the notes, the muted steps and the
/// settings after the end of the part stay, up to beat 32. Without it, the part has all steps of its bars and
/// nothing after them. Strings and lists are limited in length, numbers to their ranges, and bad notes are
/// removed. The function never throws. It fails with a message if there is no JSON object, no voice code or
/// no note that plays (see NotesRule), if "pitched" is not true or false, or if "knobs" does not have one of
/// the two numbers of knobs, or has a knob that is not complete.
PartImportResult parsePart(std::string_view text, const PartImportOptions& = {});

/// Writes the same format, so parsePart(writePart(p, prompt)) gives an equal part.
std::string writePart(const Part&, std::string_view prompt);

} // namespace octet
