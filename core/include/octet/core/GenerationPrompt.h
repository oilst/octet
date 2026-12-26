// The texts that GrooveLM sends to a model, and the schemas of the answers (requirements G2, G3, G4, G6, K4).
// Pure functions: the same input always gives the same text.
#pragma once
#include "octet/core/AudioReference.h"
#include "octet/core/PartJson.h"
#include "octet/core/Sequencer.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

/// Longer prompts are cut before they go to the model.
inline constexpr std::size_t kMaxPromptBytes = 2000;
/// The number of knobs in an answer (F7).
inline constexpr int kAnswerKnobCount = kKnobCount;
/// For the notes of all other tracks together (F2). The 400 notes of one track always fit.
inline constexpr std::size_t kMaxHarmonyBytes = 12'000;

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
/// Backend::harmonyNote of the backend of the session.
using HarmonyNote = std::function<std::string(const TrackCode&)>;
/// The request for one track: the prompt, the session and the other tracks. The session must contain the
/// track. Other tracks count only if they show a version. The locked knobs are a separate text, because the
/// user can lock a knob before the repair. In an old session with 8 bars, the request asks for 4 bars.
///
/// If Track::matchHarmony is on, the request also has the exact notes of the other pitched tracks that the
/// user hears (F2). A track gives all of its notes or none. Above kMaxHarmonyBytes, the longest list goes
/// first. The sentence of `harmonyNote` comes after the notes.
std::string writingRequest(const Session&, const Track&, std::string_view prompt,
                           const HarmonyNote& harmonyNote = {});
/// The numbers of the tracks (slot + 1, ascending) whose notes are not in this request because of the limit.
std::vector<int> tracksAboveHarmonyLimit(const Session&, const Track&);

/// The version that the model changes (F4).
struct CurrentSound {
    const TrackVersion& version;
    TrackCode code;  // without comments if hasExaminedText(version) is false (G2)
    NoteCycle cycle; // from makeNoteCycle()
    bool keepsComposition = false; // the model cannot change the notes
};
/// The text to add after writingRequest() if the model changes a sound and does not write a new one. An
/// answer with an empty list of notes is then correct. The text does not have the title and the prompt of an
/// imported version.
std::string describeCurrentSound(const CurrentSound&);

/// What the model does with the audio clip (F5): it writes a new part, it changes the current sound, or it
/// changes only the sound, because the musician keeps the notes.
enum class AudioTask { newPart, adapt, adaptSoundOnly };

/// The text to add for an audio clip, after writingRequest() and after describeCurrentSound() (F5). It has
/// the measured values and tells what to do with them. The notes are in beats and in the scale of the
/// session. `lengthBeats` is the length of the part that the model writes or changes. The text never has the
/// name of the file, and it does not tell that the request has audio.
std::string describeAudio(const ClipMeasurements&, const Session&, double lengthBeats, AudioMode, AudioTask);
/// The prompt for writingRequest() if the user gave an audio clip and no text (F5).
std::string_view emptyPromptFor(AudioMode, AudioTask);
// A provider that attaches the audio adds attachedClipNote() after the prompt (ModelProvider.h).

/// The text to add for the locked knobs of the part, or an empty text (K4). The knobs of a sound with 4 knobs
/// have a different meaning than the ones of an answer, so their locks do not go to the model (F7).
std::string describeLockedKnobs(const Part&);
std::string partSchema();
/// False for a unit that partSchema() does not permit, for example "dB". Only a pasted part or a session file
/// can have such a unit. The request then has "none", because the answer cannot have the unit.
bool isUnitOfAnswer(std::string_view unit);

// --- step 3: repair (G6, K7) ---

/// `request` is the text of step 2 with the locked knobs. `error` has the problem that the check found.
/// `notes` is the rule for the answer. Only a request with the text of describeCurrentSound() has a rule that
/// is not `required` (F4).
std::string repairRequest(std::string_view request, std::string_view error, std::string_view previousAnswer,
                          NotesRule notes = NotesRule::required);

} // namespace octet
