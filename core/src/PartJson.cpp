#include "octet/core/PartJson.h"
#include "json_io.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace octet {
namespace {

constexpr std::size_t kMaxPartTextBytes = 2'000'000;
constexpr int kMaxJsonDepth = 12; // a session uses 8 levels
constexpr std::size_t kMaxNotes = 400;
constexpr std::size_t kMaxCodeSections = 8;
constexpr std::size_t kMaxVoiceLength = 8000;
constexpr std::size_t kMaxFxLength = 6000;
constexpr std::size_t kMaxPromptLength = 8000;
constexpr std::size_t kMaxTitleLength = 18;
constexpr std::size_t kMaxLabelLength = 12;
constexpr std::size_t kMaxUnitLength = 3;
constexpr std::size_t kMaxSectionNameLength = 32;
constexpr double kMaxKnobMagnitude = 1e9;
constexpr double kMinKnobRange = 1e-9;
constexpr double kDefaultGain = 0.6; // for a part without a level measurement

/// Cuts between characters (Unicode code points), never inside one.
std::string cutText(const std::string& text, std::size_t maxCharacters) {
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool startsCharacter = (static_cast<unsigned char>(text[i]) & 0xC0u) != 0x80u;
        if (startsCharacter && ++characters > maxCharacters)
            return text.substr(0, i);
    }
    return text;
}

bool isBlank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n\f\v") == std::string::npos;
}

} // namespace

namespace jsonio {

const Json& member(const Json& object, const char* key) {
    static const Json none;
    const auto found = object.is_object() ? object.find(key) : object.end();
    return found == object.end() ? none : *found;
}

double readNumber(const Json& value, double fallback) {
    const double number = value.is_number() ? value.get<double>() : fallback;
    return std::isfinite(number) ? number : fallback;
}

double readNumber(const Json& value, double fallback, double low, double high) {
    return std::clamp(readNumber(value, fallback), low, high);
}

std::optional<int> readInteger(const Json& value, int low, int high) {
    const double number = readNumber(value, std::nan(""));
    if (!(number >= low && number <= high) || number != std::floor(number))
        return std::nullopt;
    return static_cast<int>(number);
}

std::string readText(const Json& value, std::size_t maxCharacters) {
    return value.is_string() ? cutText(value.get_ref<const std::string&>(), maxCharacters) : std::string();
}

std::string readPrompt(const Json& value) {
    return readText(value, kMaxPromptLength);
}

int readBars(const Json& value, int fallback) {
    const auto usable = [](int bars) {
        return std::find(kBarChoices.begin(), kBarChoices.end(), bars) != kBarChoices.end();
    };
    const auto bars = readInteger(value, kBarChoices.front(), kBarChoices.back());
    if (bars && usable(*bars))
        return *bars;
    return usable(fallback) ? fallback : 4;
}

Scale readScale(const Json& value, const Scale& fallback) {
    const auto type = scaleTypeFromName(readText(member(value, "mode"), 32));
    const double root = readNumber(member(value, "root"), 0.5);
    if (!type || root != std::floor(root))
        return fallback;
    return {static_cast<int>(std::clamp(root, 0.0, 11.0)), *type};
}

OrderedJson writeScale(const Scale& scale) {
    return {{"root", scale.root}, {"mode", name(scale.type)}};
}

std::optional<Json> parseJson(std::string_view text, std::string& error) {
    // The program does not use values below this depth. Without them, hostile text uses less memory.
    const auto keep = [](int depth, Json::parse_event_t, const Json&) { return depth <= kMaxJsonDepth; };
    try {
        return Json::parse(text, keep);
    } catch (const Json::parse_error& e) {
        const auto end = text.begin() + static_cast<std::ptrdiff_t>(std::min(e.byte, text.size()));
        error = "The JSON text has an error near line " +
                std::to_string(1 + std::count(text.begin(), end, '\n')) + ".";
    } catch (const Json::out_of_range&) {
        error = "The JSON text has a number that is too large.";
    }
    return std::nullopt;
}

std::string toText(const OrderedJson& value) {
    return value.dump(1, ' ', false, OrderedJson::error_handler_t::replace);
}

} // namespace jsonio

namespace {

using namespace jsonio;

std::optional<Note> readNote(const Json& value, double lengthInBeats) {
    Note note;
    note.start = readNumber(member(value, "t"), -1.0);
    note.duration = readNumber(member(value, "dur"), 0.25, 0.02, 32.0);
    note.velocity = readNumber(member(value, "vel"), 0.8, 0.05, 1.0);
    const double pitch = std::floor(readNumber(member(value, "note"), -1.0) + 0.5);
    if (!(note.start >= 0.0 && note.start < lengthInBeats) || !(pitch >= 0.0 && pitch <= 127.0))
        return std::nullopt;
    note.pitch = static_cast<int>(pitch);
    return note;
}

/// Looks only at the first kMaxNotes entries. The result is ascending by start.
std::vector<Note> readNotes(const Json& value, double lengthInBeats) {
    std::vector<Note> notes;
    if (!value.is_array())
        return notes;
    for (std::size_t i = 0; i < std::min(value.size(), kMaxNotes); ++i)
        if (const auto note = readNote(value[i], lengthInBeats))
            notes.push_back(*note);
    std::stable_sort(notes.begin(), notes.end(),
                     [](const Note& a, const Note& b) { return a.start < b.start; });
    return notes;
}

/// The limits also keep the logarithmic travel of the knob finite.
bool isUsableRange(double min, double max) {
    const bool limited = std::abs(min) <= kMaxKnobMagnitude && std::abs(max) <= kMaxKnobMagnitude;
    return limited && max - min >= kMinKnobRange && (min <= 0.0 || std::isfinite(max / min));
}

/// `def` is the starting value. An answer of the model has only `value`: then `value` is also the start.
///
/// Rule for locks: a lock is kept only if the text has "locked": true. The answer format of the model does
/// not have this member, so a lock in the text always comes from a track that a user copied or saved.
Knob readKnob(const Json& value) {
    Knob knob;
    knob.label = readText(member(value, "label"), kMaxLabelLength);
    if (const Json& unit = member(value, "unit"); unit != kNoUnit)
        knob.unit = readText(unit, kMaxUnitLength);
    knob.min = readNumber(member(value, "min"), 0.0);
    knob.max = readNumber(member(value, "max"), 1.0);
    if (!isUsableRange(knob.min, knob.max)) {
        knob.min = 0.0;
        knob.max = 1.0;
    }
    const Json& current = member(value, "value");
    const double start = readNumber(current, (knob.min + knob.max) / 2.0);
    knob.def = readNumber(member(value, "def"), start, knob.min, knob.max);
    knob.value = readNumber(current, knob.def, knob.min, knob.max);
    knob.locked = member(value, "locked") == true;
    return knob;
}

std::vector<int> readMutedSteps(const Json& value, int bars) {
    std::vector<int> steps;
    if (!value.is_array())
        return steps;
    for (const Json& entry : value)
        if (const auto step = readInteger(entry, 0, bars * kStepsPerBar - 1))
            steps.push_back(*step);
    std::sort(steps.begin(), steps.end());
    steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
    return steps;
}

std::size_t maxCodeLength(std::string_view section) {
    return section == "fx" ? kMaxFxLength : kMaxVoiceLength;
}

/// The answer format has only the sections "voice" and "fx".
TrackCode readVoiceAndFx(const Json& object) {
    TrackCode code;
    for (const char* section : {"voice", "fx"})
        if (const Json& text = member(object, section); text.is_string())
            code.push_back({section, readText(text, maxCodeLength(section))});
    return code;
}

/// Everything except the code.
Part readPartData(const Json& object, int defaultBars, const Scale& defaultScale) {
    Part part;
    part.title = readText(member(object, "title"), kMaxTitleLength);
    part.pitched = member(object, "pitched") != false;
    part.bars = readBars(member(object, "bars"), defaultBars);
    part.scale = readScale(member(object, "key"), defaultScale);
    part.gain = readNumber(member(object, "gain"), kDefaultGain, kMinPartGain, kMaxPartGain);
    part.notes = readNotes(member(object, "notes"), part.lengthInBeats());
    part.mutedSteps = readMutedSteps(member(object, "off"), part.bars);
    const Json& knobs = member(object, "knobs");
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        part.knobs[i] = readKnob(knobs.is_array() && i < knobs.size() ? knobs[i] : Json());
    return part;
}

OrderedJson writeNotes(const std::vector<Note>& notes) {
    auto list = OrderedJson::array();
    for (const Note& n : notes)
        list.push_back({{"t", n.start}, {"dur", n.duration}, {"note", n.pitch}, {"vel", n.velocity}});
    return list;
}

OrderedJson writeKnobs(const std::array<Knob, kKnobCount>& knobs) {
    auto list = OrderedJson::array();
    for (const Knob& k : knobs)
        list.push_back({{"label", k.label},
                        {"min", k.min},
                        {"max", k.max},
                        {"def", k.def},
                        {"value", k.value},
                        {"unit", k.unit},
                        {"locked", k.locked}});
    return list;
}

/// Everything except the code.
void writePartData(OrderedJson& object, const Part& part) {
    object["title"] = part.title;
    object["pitched"] = part.pitched;
    object["bars"] = part.bars;
    object["key"] = writeScale(part.scale);
    object["gain"] = part.gain;
    object["knobs"] = writeKnobs(part.knobs);
    object["off"] = part.mutedSteps;
    object["notes"] = writeNotes(part.notes);
}

void applyLockedKnobs(Part& part, const PartImportOptions& options) {
    if (!options.currentKnobs)
        return;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if ((*options.currentKnobs)[i].locked)
            part.knobs[i] = (*options.currentKnobs)[i];
}

void nameUnnamed(Part& part) {
    if (part.title.empty())
        part.title = "Track";
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if (part.knobs[i].label.empty())
            part.knobs[i].label = "Knob " + std::to_string(i + 1);
}

PartImportResult failure(std::string message) {
    PartImportResult result;
    result.error = std::move(message);
    return result;
}

/// Returns the problem, or an empty text. These members have no default, because a wrong guess changes the
/// part: without "pitched", a new scale moves the drums of a drum part (T5). A session is read without this
/// check, because an old file must open.
std::string findStructureProblem(const Json& object) {
    if (!member(object, "pitched").is_boolean())
        return "The member \"pitched\" must be true or false.";
    const Json& knobs = member(object, "knobs");
    if (!knobs.is_array() || knobs.size() != static_cast<std::size_t>(kKnobCount))
        return "The member \"knobs\" must be a list of " + std::to_string(kKnobCount) + " knobs.";
    for (std::size_t i = 0; i < knobs.size(); ++i)
        if (!member(knobs[i], "label").is_string() || !member(knobs[i], "min").is_number() ||
            !member(knobs[i], "max").is_number() || !member(knobs[i], "value").is_number())
            return "Knob " + std::to_string(i + 1) +
                   " must have the text \"label\" and the numbers \"min\", \"max\" and \"value\".";
    return {};
}

/// The lowest number of bars that contains the start of each note, but not less than `lowest` (T6). Notes
/// that start after the highest number of bars do not count.
int barsForNotes(const std::vector<Note>& notes, int lowest) {
    double lastStart = 0.0;
    for (const Note& note : notes)
        if (note.start < kBarChoices.back() * kBeatsPerBar)
            lastStart = note.start;
    for (const int bars : kBarChoices)
        if (bars >= lowest && lastStart < bars * kBeatsPerBar)
            return bars;
    return kBarChoices.back();
}

PartImportResult parsePartText(std::string_view text, const PartImportOptions& options) {
    const auto first = text.find('{');
    const auto last = text.rfind('}');
    if (first == std::string_view::npos || last == std::string_view::npos || last < first)
        return failure("The text has no JSON object.");
    if (text.size() > kMaxPartTextBytes)
        return failure("The text is too long for one track.");

    std::string error;
    // Starts at the start of the text, so that the line number in a message is correct.
    std::string json(text.substr(0, last + 1));
    for (std::size_t i = 0; i < first; ++i)
        if (json[i] != '\n')
            json[i] = ' ';
    const auto object = parseJson(json, error);
    if (!object)
        return failure(error);

    // With the notes that no part can have, because they start after the highest number of bars.
    const auto allNotes = readNotes(member(*object, "notes"), std::numeric_limits<double>::infinity());
    const int defaultBars = barsForNotes(allNotes, readBars({}, options.defaultBars));
    Part part = readPartData(*object, defaultBars, options.defaultScale);
    part.code = readVoiceAndFx(*object);
    if (isBlank(codeSection(part.code, "voice")))
        return failure("The track has no voice code.");
    if (std::string problem = findStructureProblem(*object); !problem.empty())
        return failure(std::move(problem));
    if (part.notes.empty())
        return failure("The track has no usable notes in its " + std::to_string(part.bars) +
                       (part.bars == 1 ? " bar." : " bars."));
    applyLockedKnobs(part, options);
    nameUnnamed(part);
    PartImportResult result;
    result.removedNotes = static_cast<int>(allNotes.size() - part.notes.size());
    result.hasTooManyNotes = member(*object, "notes").size() > kMaxNotes;
    result.prompt = readPrompt(member(*object, "prompt"));
    result.part = std::move(part);
    return result;
}

} // namespace

namespace jsonio {

// A session keeps the code as a list, because a different backend can have different section names (S5).
OrderedJson writeSessionPart(const Part& part) {
    OrderedJson object;
    writePartData(object, part);
    object["code"] = OrderedJson::array();
    for (const CodeSection& section : part.code)
        object["code"].push_back({{"name", section.name}, {"text", section.text}});
    return object;
}

/// Accepts a part without code or notes: a saved version must not disappear.
Part readSessionPart(const Json& object, int defaultBars, const Scale& defaultScale) {
    Part part = readPartData(object, defaultBars, defaultScale);
    const Json& code = member(object, "code");
    if (!code.is_array())
        return part;
    for (std::size_t i = 0; i < std::min(code.size(), kMaxCodeSections); ++i) {
        std::string section = readText(member(code[i], "name"), kMaxSectionNameLength);
        std::string text = readText(member(code[i], "text"), maxCodeLength(section));
        if (!section.empty())
            part.code.push_back({std::move(section), std::move(text)});
    }
    return part;
}

} // namespace jsonio

PartImportResult parsePart(std::string_view text, const PartImportOptions& options) {
    try {
        return parsePartText(text, options);
    } catch (const std::exception&) { // for example, no memory
        return failure("The track text could not be read.");
    }
}

std::string writePart(const Part& part, std::string_view prompt) {
    OrderedJson object;
    if (!prompt.empty())
        object["prompt"] = prompt;
    writePartData(object, part);
    // The format has no other sections. Without an "fx" section there is no "fx" member.
    for (const char* member : {"voice", "fx"})
        for (const CodeSection& section : part.code)
            if (section.name == member && !object.contains(member))
                object[member] = section.text;
    return toText(object);
}

} // namespace octet
