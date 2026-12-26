// The parts of a request that GenerationPrompt.cpp and ExplanationPrompt.cpp share, so that a model gets the
// same description of a session in each request.
#pragma once
#include "json_io.h"
#include "octet/core/GenerationPrompt.h"
#include <cstddef>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace octet::prompttext {

/// Cuts at the start of a character, so the text stays valid UTF-8.
std::string cut(std::string_view text, std::size_t maxBytes);
/// JSON quotes show the model where the text of a user starts and ends. Bad UTF-8 does no harm.
std::string quote(std::string_view text);

/// With a decimal point, also if the host selected a language with a decimal comma.
std::ostringstream makeNumberStream();
/// With six digits at most.
std::string number(double value);
double roundNumber(double value);
/// A whole number has no ".0", as in number().
OrderedJson exactNumber(double value);

std::string scaleNotes(const Scale&);
/// The notes and the length as the session plays them (T5, T6, T8).
std::string describeNotes(const Part&, const Session&);
/// The notes of one pass in the format of the answer.
OrderedJson writeCycle(const NoteCycle&);
/// The line about the prompts of the sound, or an empty text.
std::string describeOrigin(const TrackVersion&);

/// The JSON object in the answer of a model. An agent tool can write text around it, as in parsePart(). No
/// value if there is no object.
std::optional<Json> findObject(std::string_view answer);

struct OtherTrack {
    int number = 0; // as in the interface
    const TrackVersion* version = nullptr;
    std::string harmony; // the line with its notes, or empty
    bool isAboveLimit = false;
};
/// The other tracks that show a version, in the order of the session. `hasNotes`: with the notes of the
/// pitched ones that the user hears (F2).
std::vector<OtherTrack> findOtherTracks(const Session&, const Track&, bool hasNotes);

/// What the model does with the list of the other tracks. The second text is for a list with notes.
struct OtherTracksIntroduction {
    std::string_view withoutNotes;
    std::string_view withNotes;
};
std::string describeOtherTracks(const Session&, const Track&, bool hasNotes, const OtherTracksIntroduction&,
                                const HarmonyNote&);

} // namespace octet::prompttext
