// The texts that Octet sends to a model, and the schemas of the answers (requirements G2, G3, G4, G6, K4).
// Pure functions: the same input always gives the same text.
#pragma once
#include "octet/core/Model.h"
#include <string>
#include <string_view>

namespace octet {

/// Longer prompts are cut before they go to the model.
inline constexpr std::size_t kMaxPromptBytes = 2000;

// --- step 1: replace the names of artists, bands, songs and albums (G2) ---

std::string nameInstructions();
std::string nameRequest(std::string_view userPrompt);
std::string nameSchema();

struct NameAnswer {
    std::string prompt; // the text for the next step
    bool replaced = false;
    bool ok = false; // false: the answer was not usable
};
NameAnswer parseNameAnswer(std::string_view answer, std::string_view userPrompt);

// --- step 2: write the track (G3, G4) ---

/// The instructions that do not change: the task, the answer format and the reference text of the backend.
std::string writingInstructions(std::string_view referenceText);
/// The request for one track: the prompt, the session and the other tracks. The session must contain the
/// track. Other tracks count only if they show a version. The locked knobs are a separate text, because the
/// user can lock a knob before the repair. In an old session with 8 bars, the request asks for 4 bars.
std::string writingRequest(const Session&, const Track&, std::string_view prompt);
/// The text to add for the locked knobs of the part, or an empty text (K4).
std::string describeLockedKnobs(const Part&);
std::string partSchema();

// --- step 3: repair (G6, K7) ---

/// `request` is the text of step 2 with the locked knobs. `error` has the problem that the check found.
std::string repairRequest(std::string_view request, std::string_view error, std::string_view previousAnswer);

} // namespace octet
