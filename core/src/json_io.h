// JSON functions that PartJson.cpp and SessionCodec.cpp share, so that sessions and pasted parts have the
// same limits. PartJson.cpp has the definitions.
#pragma once
#include "octet/core/Model.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace octet {

using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;

namespace jsonio {

/// The unit of a knob without a unit, in an answer of the model. A session has an empty text.
inline constexpr const char* kNoUnit = "none";

/// The member, or a null value if `object` is not an object or does not have it.
const Json& member(const Json& object, const char* key);
double readNumber(const Json& value, double fallback);
double readNumber(const Json& value, double fallback, double low, double high);
/// Empty if the value is not a whole number from low to high. Accepts 4.0 as 4.
std::optional<int> readInteger(const Json& value, int low, int high);
std::string readText(const Json& value, std::size_t maxCharacters);
std::string readPrompt(const Json& value);
int readBars(const Json& value, int fallback);
Scale readScale(const Json& value, const Scale& fallback);
OrderedJson writeScale(const Scale& scale);
/// Returns an empty optional and sets `error` if the text is not JSON.
std::optional<Json> parseJson(std::string_view text, std::string& error);
/// Writes text that is always valid UTF-8 and valid JSON. A number that is not finite becomes null.
std::string toText(const OrderedJson& value);
OrderedJson writeSessionPart(const Part& part);
/// Version 1 of the session has no length of a track. The part then plays as many steps as it did in the
/// session of that time.
Part readSessionPart(const Json& object, int formatVersion, int sessionBars, const Scale& defaultScale);
OrderedJson writeNoteSet(const NoteSet& set);
/// Members that are missing get the value of the part of the same version.
NoteSet readNoteSet(const Json& object, const Part& part);

} // namespace jsonio
} // namespace octet
