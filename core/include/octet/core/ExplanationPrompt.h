// The texts for the explanation of a sound and its composition (F12): the request, the schema and the parser
// of the answer. Pure functions: the same input always gives the same text.
#pragma once
#include "octet/core/Backend.h"
#include "octet/core/Model.h"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

/// For each of the two texts. The rest of a longer text goes away.
inline constexpr std::size_t kMaxExplanationCharacters = 4000;

/// The first line of the register for the user, for example "Modules: Plaits (open source code by Mutable
/// Instruments), Galactic (Airwindows)." Each original has its name one time.
std::string describeModules(const std::vector<SoundModule>&, std::string_view backendName);

/// The instructions that do not change.
std::string explanationInstructions();
/// The request for the current version of the track, which must have one, from the backend of this version.
/// Only this request has the names of the originals of the modules (F9). The text does not have the title,
/// the prompt and the comments of an imported version (G2). It has the notes of the other tracks also if
/// Track::matchHarmony is off, because the model explains and does not write.
std::string explanationRequest(const Session&, const Track&, const Backend&);
std::string explanationSchema();

/// Without a value if the answer is not usable. The texts have no Markdown signs at the start of a line. The
/// result has no model.
std::optional<Explanation> parseExplanation(std::string_view answer);

} // namespace octet
