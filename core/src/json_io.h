// JSON functions that PartJson.cpp, SessionCodec.cpp and Preset.cpp share, so that sessions, pasted parts and
// presets have the same limits. PartJson.cpp has the definitions.
#pragma once
#include "octet/core/Model.h"
#include <array>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;

namespace jsonio {

/// The unit of a knob without a unit, in an answer of the model. A session has an empty text.
inline constexpr const char* kNoUnit = "none";
/// Of a backend, a provider or a model.
inline constexpr std::size_t kMaxNameLength = 200;

/// The member, or a null value if `object` is not an object or does not have it.
const Json& member(const Json& object, const char* key);
double readNumber(const Json& value, double fallback);
double readNumber(const Json& value, double fallback, double low, double high);
/// Empty if the value is not a whole number from low to high. Accepts 4.0 as 4.
std::optional<int> readInteger(const Json& value, int low, int high);
std::string readText(const Json& value, std::size_t maxCharacters);
std::string readPrompt(const Json& value);
/// True if the text has only spaces and line breaks.
bool isBlank(const std::string& text);
/// Empty if the value is not a number of bars that a part can have: 1 to 4, or 8 in an old session.
std::optional<int> readBars(const Json& value);
int readBars(const Json& value, int fallback);
Scale readScale(const Json& value, const Scale& fallback);
OrderedJson writeScale(const Scale& scale);
/// Returns an empty optional and sets `error` if the text is not JSON.
std::optional<Json> parseJson(std::string_view text, std::string& error);
/// Writes text that is always valid UTF-8 and valid JSON. A number that is not finite becomes null.
std::string toText(const OrderedJson& value);

// --- the lists of a part ---

/// The members for a knob in the object with the four knob pages (F7): "filter" and "knob1" for the place 12.
std::string pageMember(std::size_t knob);
std::string knobMember(std::size_t knob);

/// "Track" if the text is empty.
std::string readTitle(const Json& value);
/// Removes bad notes and looks only at the first kMaxNotes entries. The result is ascending by start.
std::vector<Note> readNotes(const Json& value, double lengthInBeats);
OrderedJson writeNotes(const std::vector<Note>& notes);
std::vector<int> readMutedSteps(const Json& value, int numSteps);
/// Limits the step values to the ranges of the knobs. The first entry of a step counts. The result is
/// ascending by step.
std::vector<StepSettings> readStepSettings(const Json& value, int numSteps, const KnobList& knobs);
/// `values` of a step has one entry for each of the `numKnobs` knobs of the part or of the patch.
OrderedJson writeStepSettings(const std::vector<StepSettings>& list, std::size_t numKnobs);
/// The numbers of knobs that a text can have (F7). An answer of a model has 16.
enum class KnobCounts { four, fourOrSixteen, sixteen };
/// Reads a list. With `fourOrSixteen`, a list with up to 4 entries gives 4 knobs, and a longer list gives 16.
/// More entries do not count. A knob that is missing or bad gets defaults. See findKnobsProblem().
KnobList readKnobs(const Json& value, KnobCounts counts);
OrderedJson writeKnobs(const KnobList& knobs);
/// A list, because a different backend can have different section names (S5).
TrackCode readCode(const Json& value);
OrderedJson writeCode(const TrackCode& code);
/// These two functions return the problem, or an empty text. The members have no default, because a wrong
/// guess changes the part: without "pitched", a new scale moves the drums of a drum part (T5). A session is
/// read without this check, because an old file must open.
std::string findPitchedProblem(const Json& object);
std::string findKnobsProblem(const Json& knobs, KnobCounts counts);

// --- a part of a session ---

OrderedJson writeSessionPart(const Part& part);
/// Version 1 of the session has no length of a track. The part then plays as many steps as it did in the
/// session of that time. Before version 3, each part has 4 knobs (F7).
Part readSessionPart(const Json& object, int formatVersion, int sessionBars, const Scale& defaultScale);
OrderedJson writeNoteSet(const NoteSet& set);
/// Members that are missing get the value of the part of the same version.
NoteSet readNoteSet(const Json& object, const Part& part);

} // namespace jsonio
} // namespace octet
