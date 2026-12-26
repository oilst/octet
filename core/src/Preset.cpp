#include "octet/core/Preset.h"
#include "composition.h"
#include "json_io.h"
#include <algorithm>
#include <exception>
#include <utility>

namespace octet {
namespace {

using namespace jsonio;

constexpr const char* kFormatName = "octet-preset";
// Independent of the version of the session. A patch with 16 knobs needs version 2 (F7). All other presets
// have version 1, so an older GrooveLM can load them.
constexpr int kFormatVersion = 1;
constexpr int kVersionWithPages = 2;
constexpr double kMaxStoredBeats = static_cast<double>(kMaxStoredSteps) * kBeatsPerBar / kStepsPerBar;
constexpr std::size_t kMaxModeLength = 32;

// --- the two halves of a version ---

Patch patchOf(const TrackVersion& version) {
    const Part& part = version.part;
    Patch patch{part.title,     version.backendId,     version.provider, version.model,
                version.prompt, part.isSoundPitched(), part.code,        part.knobs};
    for (Knob& knob : patch.knobs)
        knob.locked = false;
    return patch;
}

Composition compositionOf(const Part& part) {
    return {part.pitched, part.scale, part.bars, part.steps, part.notes, part.mutedSteps, part.stepSettings};
}

void setPatch(TrackVersion& version, const Patch& patch) {
    version.prompt = patch.prompt;
    version.backendId = patch.backendId;
    version.provider = patch.provider;
    version.model = patch.model;
    version.part.title = patch.title;
    version.part.pitched = patch.pitched;
    version.part.code = patch.code;
    version.part.knobs = patch.knobs;
}

/// "Reset notes" (F6) has nothing to bring back, because the saved notes are not in a preset.
void setComposition(TrackVersion& version, const Composition& composition) {
    setPattern(version, {composition.pitched, composition.notes, composition.scale, composition.bars,
                         composition.steps, composition.mutedSteps, composition.stepSettings, std::nullopt});
}

// --- the file ---

OrderedJson writePatch(const Patch& patch) {
    OrderedJson knobs = writeKnobs(patch.knobs);
    for (OrderedJson& knob : knobs)
        knob.erase("locked");
    return {{"title", patch.title},
            {"pitched", patch.pitched},
            {"backend", patch.backendId},
            {"provider", patch.provider},
            {"model", patch.model},
            {"prompt", patch.prompt},
            {"knobs", std::move(knobs)},
            {"code", writeCode(patch.code)}};
}

/// The members have the names of a session part with the format version 2.
OrderedJson writeComposition(const Composition& composition, std::size_t numKnobs) {
    OrderedJson object{{"pitched", composition.pitched},
                       {"key", writeScale(composition.scale)},
                       {"bars", composition.bars},
                       {"steps", composition.steps}};
    if (!composition.mutedSteps.empty())
        object["off"] = composition.mutedSteps;
    if (!composition.stepSettings.empty())
        object["stepSettings"] = writeStepSettings(composition.stepSettings, numKnobs);
    object["notes"] = writeNotes(composition.notes);
    return object;
}

/// Returns the problem, or an empty text.
std::string readPatch(const Json& object, KnobCounts counts, Patch& patch) {
    patch.title = readTitle(member(object, "title"));
    patch.backendId = readText(member(object, "backend"), kMaxNameLength);
    patch.provider = readText(member(object, "provider"), kMaxNameLength);
    patch.model = readText(member(object, "model"), kMaxNameLength);
    patch.prompt = readPrompt(member(object, "prompt"));
    patch.pitched = member(object, "pitched") == true;
    patch.code = readCode(member(object, "code"));
    patch.knobs = readKnobs(member(object, "knobs"), counts);
    for (Knob& knob : patch.knobs)
        knob.locked = false;
    if (std::all_of(patch.code.begin(), patch.code.end(),
                    [](const CodeSection& section) { return isBlank(section.text); }))
        return "The patch has no code.";
    if (isBlank(patch.backendId))
        return "The patch has no backend.";
    if (std::string problem = findPitchedProblem(object); !problem.empty())
        return problem;
    return findKnobsProblem(member(object, "knobs"), counts);
}

/// Unlike readScale(), this does not accept a root outside its range.
bool isScale(const Json& value) {
    return readInteger(member(value, "root"), 0, 11) &&
           scaleTypeFromName(readText(member(value, "mode"), kMaxModeLength));
}

/// Returns the problem, or an empty text. `patch` is null if the preset has only a composition. The step
/// values then have no knobs, so they do not count.
std::string readComposition(const Json& object, const Patch* patch, Composition& composition) {
    if (std::string problem = findPitchedProblem(object); !problem.empty())
        return problem;
    composition.pitched = member(object, "pitched") == true;
    const Json& key = member(object, "key");
    if (!isScale(key))
        return "The member \"key\" is not a scale.";
    composition.scale = readScale(key, {});
    const auto bars = readBars(member(object, "bars"));
    const auto steps = readInteger(member(object, "steps"), 1, bars.value_or(0) * kStepsPerBar);
    if (!bars || !steps)
        return "The composition has no usable length.";
    composition.bars = *bars;
    composition.steps = *steps;
    const Json& notes = member(object, "notes");
    if (notes.is_array() && notes.size() > kMaxNotes)
        return "The composition has more than " + std::to_string(kMaxNotes) + " notes.";
    composition.notes = readNotes(notes, kMaxStoredBeats);
    composition.mutedSteps = readMutedSteps(member(object, "off"), kMaxStoredSteps);
    composition.stepSettings = readStepSettings(member(object, "stepSettings"), kMaxStoredSteps,
                                                patch != nullptr ? patch->knobs : Patch{}.knobs);
    if (patch == nullptr)
        removeStepValues(composition.stepSettings);
    TrackVersion version;
    setComposition(version, composition);
    return countNotes(version.part) == 0 ? "The composition has no usable notes." : "";
}

PresetLoadResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

PresetLoadResult parsePresetText(std::string_view text) {
    if (text.size() > kMaxPresetBytes)
        return failure("The preset is too large.");
    std::string error;
    const auto object = parseJson(text, error);
    if (!object)
        return failure(error);
    const Json& version = member(*object, "version");
    if (member(*object, "format") != kFormatName || !version.is_number())
        return failure("This is not a GrooveLM preset.");
    if (version.get<double>() > kVersionWithPages)
        return failure("A newer version of GrooveLM made this preset. Update GrooveLM to load it.");
    const auto formatVersion = readInteger(version, kFormatVersion, kVersionWithPages);
    if (!formatVersion)
        return failure("This preset has an unknown format version.");

    PresetLoadResult result;
    Preset& preset = result.preset.emplace();
    const Json& patch = member(*object, "patch");
    const Json& composition = member(*object, "composition");
    if (patch.is_null() && composition.is_null())
        return failure("The preset has no patch and no composition.");
    if (!patch.is_null())
        error = readPatch(
            patch, formatVersion == kVersionWithPages ? KnobCounts::fourOrSixteen : KnobCounts::four,
            preset.patch.emplace());
    if (error.empty() && !composition.is_null())
        error = readComposition(composition, preset.patch ? &*preset.patch : nullptr,
                                preset.composition.emplace());
    return error.empty() ? std::move(result) : failure(std::move(error));
}

// --- the join ---

std::string describeMix(bool isPitchedPatch, bool hasPitchedNotes) {
    if (isPitchedPatch == hasPitchedNotes)
        return {};
    return isPitchedPatch ? "The patch is for pitched notes, but the notes are drums."
                          : "The patch is for drums, but the notes are pitched.";
}

} // namespace

Preset makePreset(const TrackVersion& version, PresetContent content) {
    Preset preset;
    if (content != PresetContent::composition)
        preset.patch = patchOf(version);
    if (content != PresetContent::patch)
        preset.composition = compositionOf(version.part);
    if (!preset.patch)
        removeStepValues(preset.composition->stepSettings);
    return preset;
}

std::string writePreset(const Preset& preset) {
    const bool hasPages = preset.patch && preset.patch->knobs.hasPages();
    OrderedJson object{{"format", kFormatName}, {"version", hasPages ? kVersionWithPages : kFormatVersion}};
    if (preset.patch)
        object["patch"] = writePatch(*preset.patch);
    if (preset.composition)
        object["composition"] = writeComposition(
            *preset.composition, preset.patch ? preset.patch->knobs.size() : Patch{}.knobs.size());
    return toText(object);
}

PresetLoadResult parsePreset(std::string_view text) {
    try {
        return parsePresetText(text);
    } catch (const std::exception&) { // for example, no memory
        return failure("The preset could not be read.");
    }
}

JoinResult joinPreset(const Preset& preset, const TrackVersion* source, const Scale& sessionScale) {
    JoinResult result;
    TrackVersion& version = result.version;
    if (preset.patch)
        setPatch(version, *preset.patch);
    else
        version = *source;
    version.explanation.reset(); // it is about the source (F12)
    version.origin = VersionOrigin::preset;
    const bool isPitchedPatch = version.part.isSoundPitched();
    if (preset.composition) {
        setComposition(version, *preset.composition);
    } else if (source != nullptr && countNotes(source->part) > 0) {
        copyComposition(version, *source);
    } else {
        setPattern(version, makeTestPattern(isPitchedPatch, sessionScale));
        result.note = "The track had no notes, so GrooveLM added a test pattern.";
        return result;
    }
    version.part.mixed = isPitchedPatch != version.part.pitched; // for the next preset
    result.note = describeMix(isPitchedPatch, version.part.pitched);
    return result;
}

} // namespace octet
