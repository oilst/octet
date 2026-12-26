#include "octet/core/PartJson.h"
#include "json_io.h"
#include "octet/core/JsonReader.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace octet {
namespace {

constexpr std::size_t kMaxPartTextBytes = 2'000'000;
constexpr std::size_t kMaxJsonDepth = 12; // a session uses 9 levels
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
constexpr const char* kDefaultTitle = "Track";
constexpr double kDefaultGain = 0.6; // for a part without a level measurement
constexpr double kStepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
constexpr const char* kProbability = "probability"; // the kinds of a condition
constexpr const char* kRatio = "ratio";
constexpr const char* kFirst = "first";
/// The members of the object with the knob pages, in the order of KnobPage (F7).
constexpr std::array<const char*, kKnobCount / kKnobsPerPage> kPageMembers{"texture", "shape", "effects",
                                                                           "filter"};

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

bool isUsableBars(int bars) {
    return bars == kLegacyBars ||
           std::find(kBarChoices.begin(), kBarChoices.end(), bars) != kBarChoices.end();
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

bool isBlank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n\f\v") == std::string::npos;
}

std::optional<int> readBars(const Json& value) {
    const auto bars = readInteger(value, kBarChoices.front(), kLegacyBars);
    return bars && isUsableBars(*bars) ? bars : std::nullopt;
}

int readBars(const Json& value, int fallback) {
    return readBars(value).value_or(isUsableBars(fallback) ? fallback : 4);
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
    return JsonReader::read(text, kMaxJsonDepth, &error);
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
    note.duration = readNumber(member(value, "dur"), 0.25, kMinNoteBeats, kMaxNoteBeats);
    note.velocity = readNumber(member(value, "vel"), 0.8, kMinVelocity, 1.0);
    const double pitch = std::floor(readNumber(member(value, "note"), -1.0) + 0.5);
    if (!(note.start >= 0.0 && note.start < lengthInBeats) || !(pitch >= 0.0 && pitch <= 127.0))
        return std::nullopt;
    note.pitch = static_cast<int>(pitch);
    return note;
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

/// A whole number in its range. A fraction is rounded, as for the pitch of a note.
int readCount(const Json& value, int fallback, int low, int high) {
    return static_cast<int>(std::floor(readNumber(value, fallback, low, high) + 0.5));
}

/// Without a usable number, the part plays all of its bars.
int readSteps(const Json& value, int bars) {
    const int all = bars * kStepsPerBar;
    return readCount(value, all, 1, all);
}

/// Empty if the rate is unknown.
std::optional<Retrig> readRetrig(const Json& value) {
    const std::string text = readText(member(value, "rate"), kMaxLabelLength);
    const auto rate =
        std::find_if(kRetrigRates.begin(), kRetrigRates.end(), [&](RetrigRate r) { return name(r) == text; });
    if (rate == kRetrigRates.end())
        return std::nullopt;
    const Retrig defaults;
    return Retrig{*rate, readCount(member(value, "length"), defaults.length, 1, kMaxSteps),
                  readNumber(member(value, "fade"), defaults.fade, -1.0, 1.0)};
}

/// Empty if the kind is unknown.
std::optional<StepCondition> readCondition(const Json& value) {
    StepCondition condition;
    const std::string kind = readText(member(value, "kind"), kMaxLabelLength);
    if (kind == kProbability) {
        condition.kind = StepCondition::Kind::probability;
        condition.percent = readCount(member(value, "percent"), condition.percent, 1, kMaxPercent);
    } else if (kind == kRatio) {
        condition.kind = StepCondition::Kind::ratio;
        condition.b = readCount(member(value, "b"), condition.b, kMinRatioCycles, kMaxRatioCycles);
        condition.a = readCount(member(value, "a"), condition.a, 1, condition.b);
    } else if (kind == kFirst) {
        condition.kind = StepCondition::Kind::first;
    } else {
        return std::nullopt;
    }
    condition.inverted = member(value, "inverted") == true;
    return condition;
}

StepSettings readSettingsOfStep(const Json& value, int step, const KnobList& knobs) {
    StepSettings settings;
    settings.step = step;
    settings.shift = readNumber(member(value, "shift"), 0.0, -0.5, 0.5);
    settings.retrig = readRetrig(member(value, "retrig"));
    settings.condition = readCondition(member(value, "condition"));
    const Json& values = member(value, "values");
    for (std::size_t i = 0; i < std::min(values.is_array() ? values.size() : 0, knobs.size()); ++i)
        if (values[i].is_number())
            settings.values[i] = readNumber(values[i], knobs[i].value, knobs[i].min, knobs[i].max);
    return settings;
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

/// Which text gives the length of the part and the notes after its end.
enum class LengthRules {
    fullBars, // no "steps": the part plays all of its bars and has nothing after them
    ownSteps  // "steps" is the length, and everything before kMaxStoredSteps stays
};

/// Everything except the code and the step settings.
Part readPartData(const Json& object, KnobList knobs, int bars, LengthRules rules,
                  const Scale& defaultScale) {
    const bool hasOwnSteps = rules == LengthRules::ownSteps;
    Part part;
    part.title = readText(member(object, "title"), kMaxTitleLength);
    part.pitched = member(object, "pitched") != false;
    part.bars = bars;
    part.steps = hasOwnSteps ? readSteps(member(object, "steps"), bars) : bars * kStepsPerBar;
    part.scale = readScale(member(object, "key"), defaultScale);
    part.gain = readNumber(member(object, "gain"), kDefaultGain, kMinPartGain, kMaxPartGain);
    const int storedSteps = hasOwnSteps ? kMaxStoredSteps : part.steps;
    part.notes = readNotes(member(object, "notes"), storedSteps / kStepsPerBeat);
    part.mutedSteps = readMutedSteps(member(object, "off"), storedSteps);
    part.knobs = std::move(knobs);
    return part;
}

OrderedJson writeCondition(const StepCondition& condition) {
    OrderedJson object;
    switch (condition.kind) {
    case StepCondition::Kind::probability:
        object = {{"kind", kProbability}, {"percent", condition.percent}};
        break;
    case StepCondition::Kind::ratio:
        object = {{"kind", kRatio}, {"a", condition.a}, {"b", condition.b}};
        break;
    case StepCondition::Kind::first:
        object = {{"kind", kFirst}};
        break;
    }
    if (condition.inverted)
        object["inverted"] = true;
    return object;
}

OrderedJson writeRetrig(const Retrig& retrig) {
    OrderedJson object{{"rate", name(retrig.rate)}};
    if (retrig.length != Retrig{}.length)
        object["length"] = retrig.length;
    if (retrig.fade != Retrig{}.fade)
        object["fade"] = retrig.fade;
    return object;
}

/// Everything except the code.
void writePartData(OrderedJson& object, const Part& part) {
    object["title"] = part.title;
    object["pitched"] = part.pitched;
    if (part.mixed) // optional: only after some presets
        object["mixed"] = true;
    object["bars"] = part.bars;
    object["steps"] = part.steps;
    object["key"] = writeScale(part.scale);
    object["gain"] = part.gain;
    object["knobs"] = writeKnobs(part.knobs);
    object["off"] = part.mutedSteps;
    if (!part.stepSettings.empty())
        object["stepSettings"] = writeStepSettings(part.stepSettings, part.knobs.size());
    object["notes"] = writeNotes(part.notes);
}

/// The places have a different meaning if the numbers of the knobs are different (F7).
void applyLockedKnobs(Part& part, const PartImportOptions& options) {
    if (!options.currentKnobs || options.currentKnobs->size() != part.knobs.size())
        return;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if ((*options.currentKnobs)[i].locked)
            replaceKnob(part, i, (*options.currentKnobs)[i]);
}

void nameUnnamed(Part& part) {
    if (part.title.empty())
        part.title = kDefaultTitle;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if (part.knobs[i].label.empty())
            part.knobs[i].label = "Knob " + std::to_string(i + 1);
}

PartImportResult failure(std::string message) {
    PartImportResult result;
    result.error = std::move(message);
    return result;
}

/// The lowest number of bars that contains the start of each note, but not less than `lowest` (T6). Notes
/// that start after the highest number of bars do not count. An old session with 8 bars gets 4 bars.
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

/// The answer of a model has 4 bars at most, except for PartImportOptions::hasLegacyBars.
int readBarsOfText(const Json& object, const std::vector<Note>& allNotes, const PartImportOptions& options) {
    if (options.hasLegacyBars)
        return kLegacyBars;
    const int bars = barsForNotes(allNotes, readBars({}, options.defaultBars));
    const int result = readBars(member(object, "bars"), bars);
    return result == kLegacyBars && !options.acceptsSteps ? bars : result;
}

/// F4: true if the track keeps its notes. The text cannot have an error in its list then.
bool keepsNotes(const Json& notes, NotesRule rule) {
    return rule == NotesRule::ignored ||
           (rule == NotesRule::emptyKeeps && notes.is_array() && notes.empty());
}

/// Returns the problem, or an empty text.
std::string findNotesProblem(const Json& notes, const Part& part, NotesRule rule) {
    if (rule == NotesRule::emptyKeeps && !notes.is_array())
        return "The member \"notes\" must be a list. An empty list keeps the notes.";
    if (countNotes(part) == 0)
        return "The track has no usable notes in its " + displayLength(part.steps) + ".";
    return {};
}

/// Returns the problem, or an empty text. Members with other names do not count.
std::string findPagesProblem(const Json& pages) {
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Json& page = member(pages, pageMember(i).c_str());
        if (page.is_null())
            return "The member \"knobs\" has no knob page \"" + pageMember(i) + "\".";
        if (!page.is_object())
            return "The knob page \"" + pageMember(i) +
                   "\" of \"knobs\" must be an object with \"knob1\" to \"knob4\".";
        if (member(page, knobMember(i).c_str()).is_null())
            return "The knob page \"" + pageMember(i) + "\" of \"knobs\" has no \"" + knobMember(i) + "\".";
    }
    return {};
}

/// The member "knobs" is a list, or an object with the four knob pages (F7). Turns the object into a list,
/// and sets `error` if a knob is missing.
Json listKnobs(const Json& knobs, std::string& error) {
    if (!knobs.is_object())
        return knobs;
    error = findPagesProblem(knobs);
    Json list = Json::array();
    for (std::size_t i = 0; i < kKnobCount; ++i)
        list.push_back(member(member(knobs, pageMember(i).c_str()), knobMember(i).c_str()));
    return list;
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

    // With the notes that no part can have, because they start too late.
    const Json& notes = member(*object, "notes");
    const auto allNotes = readNotes(notes, std::numeric_limits<double>::infinity());
    const bool hasOwnSteps = options.acceptsSteps && member(*object, "steps").is_number();
    const LengthRules rules = hasOwnSteps ? LengthRules::ownSteps : LengthRules::fullBars;
    // The text comes from a track, or from a model. An answer of a model has 16 knobs. It can have a list,
    // because an agent tool can ignore the schema.
    const KnobCounts counts = options.acceptsSteps ? KnobCounts::fourOrSixteen : KnobCounts::sixteen;
    std::string knobsProblem;
    const Json knobs = listKnobs(member(*object, "knobs"), knobsProblem);
    if (knobsProblem.empty())
        knobsProblem = findKnobsProblem(knobs, counts);
    Part part = readPartData(*object, readKnobs(knobs, counts), readBarsOfText(*object, allNotes, options),
                             rules, options.defaultScale);
    if (options.acceptsSteps) {
        part.stepSettings = readStepSettings(member(*object, "stepSettings"),
                                             hasOwnSteps ? kMaxStoredSteps : part.steps, part.knobs);
        part.mixed = member(*object, "mixed") == true;
    }
    part.code = readVoiceAndFx(*object);
    if (isBlank(codeSection(part.code, "voice")))
        return failure("The track has no voice code.");
    for (std::string problem : {findPitchedProblem(*object), std::move(knobsProblem)})
        if (!problem.empty())
            return failure(std::move(problem));
    PartImportResult result;
    result.lastBar = hasOwnSteps ? kLegacyBars : part.bars;
    result.keepsNotes = keepsNotes(notes, options.notes);
    if (result.keepsNotes) {
        part.notes.clear();
    } else if (std::string problem = findNotesProblem(notes, part, options.notes); !problem.empty()) {
        return failure(std::move(problem));
    } else {
        result.removedNotes = static_cast<int>(allNotes.size() - part.notes.size());
        result.hasTooManyNotes = notes.size() > kMaxNotes;
    }
    applyLockedKnobs(part, options);
    nameUnnamed(part);
    result.prompt = readPrompt(member(*object, "prompt"));
    result.part = std::move(part);
    return result;
}

} // namespace

namespace jsonio {

std::string pageMember(std::size_t knob) {
    return kPageMembers[knob / kKnobsPerPage];
}

std::string knobMember(std::size_t knob) {
    return "knob" + std::to_string(knob % kKnobsPerPage + 1);
}

std::string readTitle(const Json& value) {
    std::string title = readText(value, kMaxTitleLength);
    return title.empty() ? kDefaultTitle : title;
}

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

OrderedJson writeNotes(const std::vector<Note>& notes) {
    auto list = OrderedJson::array();
    for (const Note& n : notes)
        list.push_back({{"t", n.start}, {"dur", n.duration}, {"note", n.pitch}, {"vel", n.velocity}});
    return list;
}

std::vector<int> readMutedSteps(const Json& value, int numSteps) {
    std::vector<int> steps;
    if (!value.is_array())
        return steps;
    for (const Json& entry : value)
        if (const auto step = readInteger(entry, 0, numSteps - 1))
            steps.push_back(*step);
    std::sort(steps.begin(), steps.end());
    steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
    return steps;
}

std::vector<StepSettings> readStepSettings(const Json& value, int numSteps, const KnobList& knobs) {
    std::vector<StepSettings> list;
    if (!value.is_array())
        return list;
    std::vector<bool> isUsed(static_cast<std::size_t>(numSteps));
    for (const Json& entry : value) {
        const auto step = readInteger(member(entry, "step"), 0, numSteps - 1);
        if (!step || isUsed[static_cast<std::size_t>(*step)])
            continue;
        isUsed[static_cast<std::size_t>(*step)] = true;
        if (StepSettings settings = readSettingsOfStep(entry, *step, knobs); !settings.isEmpty())
            list.push_back(std::move(settings));
    }
    std::sort(list.begin(), list.end(),
              [](const StepSettings& a, const StepSettings& b) { return a.step < b.step; });
    return list;
}

OrderedJson writeStepSettings(const std::vector<StepSettings>& list, std::size_t numKnobs) {
    auto result = OrderedJson::array();
    for (const StepSettings& settings : list) {
        OrderedJson object{{"step", settings.step}};
        if (settings.shift != 0.0)
            object["shift"] = settings.shift;
        if (settings.retrig)
            object["retrig"] = writeRetrig(*settings.retrig);
        if (settings.condition)
            object["condition"] = writeCondition(*settings.condition);
        if (settings.hasValue()) {
            auto& values = object["values"] = OrderedJson::array();
            for (std::size_t i = 0; i < numKnobs; ++i)
                values.push_back(settings.values[i] ? OrderedJson(*settings.values[i]) : OrderedJson());
        }
        result.push_back(std::move(object));
    }
    return result;
}

KnobList readKnobs(const Json& value, KnobCounts counts) {
    const std::size_t entries = value.is_array() ? value.size() : 0;
    const bool hasPages = counts == KnobCounts::sixteen ||
                          (counts == KnobCounts::fourOrSixteen && entries > kOldKnobCount);
    KnobList knobs(hasPages ? kKnobCount : kOldKnobCount);
    for (std::size_t i = 0; i < knobs.size(); ++i)
        knobs[i] = readKnob(i < entries ? value[i] : Json());
    return knobs;
}

OrderedJson writeKnobs(const KnobList& knobs) {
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

TrackCode readCode(const Json& value) {
    TrackCode code;
    for (std::size_t i = 0; i < std::min(value.is_array() ? value.size() : 0, kMaxCodeSections); ++i) {
        std::string section = readText(member(value[i], "name"), kMaxSectionNameLength);
        std::string text = readText(member(value[i], "text"), maxCodeLength(section));
        if (!section.empty())
            code.push_back({std::move(section), std::move(text)});
    }
    return code;
}

OrderedJson writeCode(const TrackCode& code) {
    auto list = OrderedJson::array();
    for (const CodeSection& section : code)
        list.push_back({{"name", section.name}, {"text", section.text}});
    return list;
}

std::string findPitchedProblem(const Json& object) {
    return member(object, "pitched").is_boolean() ? "" : "The member \"pitched\" must be true or false.";
}

std::string findKnobsProblem(const Json& knobs, KnobCounts counts) {
    const std::size_t size = knobs.is_array() ? knobs.size() : 0;
    const bool hasPages = counts != KnobCounts::four && size == kKnobCount;
    const bool isOld = counts != KnobCounts::sixteen && size == kOldKnobCount;
    if (!hasPages && !isOld)
        return counts == KnobCounts::sixteen
                   ? "The member \"knobs\" must have the knob pages \"texture\", \"shape\", \"effects\" and "
                     "\"filter\", each with \"knob1\" to \"knob4\"."
                   : std::string("The member \"knobs\" must be a list of ") +
                         (counts == KnobCounts::four ? "4" : "4 or 16") + " knobs.";
    for (std::size_t i = 0; i < knobs.size(); ++i)
        if (!member(knobs[i], "label").is_string() || !member(knobs[i], "min").is_number() ||
            !member(knobs[i], "max").is_number() || !member(knobs[i], "value").is_number())
            return displayPlace(i, hasPages) +
                   " must have the text \"label\" and the numbers \"min\", \"max\" and \"value\".";
    return {};
}

OrderedJson writeSessionPart(const Part& part) {
    OrderedJson object;
    writePartData(object, part);
    object["code"] = writeCode(part.code);
    return object;
}

/// Accepts a part without code or notes: a saved version must not disappear.
Part readSessionPart(const Json& object, int formatVersion, int sessionBars, const Scale& defaultScale) {
    const int bars = readBars(member(object, "bars"), sessionBars);
    const bool hasOwnSteps = formatVersion >= 2;
    const KnobCounts counts = formatVersion >= 3 ? KnobCounts::fourOrSixteen : KnobCounts::four;
    Part part = readPartData(object, readKnobs(member(object, "knobs"), counts), bars,
                             hasOwnSteps ? LengthRules::ownSteps : LengthRules::fullBars, defaultScale);
    if (hasOwnSteps)
        part.stepSettings = readStepSettings(member(object, "stepSettings"), kMaxStoredSteps, part.knobs);
    else // the session cut a longer part (T6). Its other notes stay
        part.steps = std::min(bars, sessionBars) * kStepsPerBar;
    part.mixed = member(object, "mixed") == true;
    part.code = readCode(member(object, "code"));
    return part;
}

OrderedJson writeNoteSet(const NoteSet& set) {
    return {{"bars", set.bars},
            {"steps", set.steps},
            {"key", writeScale(set.scale)},
            {"notes", writeNotes(set.notes)}};
}

NoteSet readNoteSet(const Json& object, const Part& part) {
    NoteSet set;
    set.bars = readBars(member(object, "bars"), part.bars);
    set.steps = readSteps(member(object, "steps"), set.bars);
    set.scale = readScale(member(object, "key"), part.scale);
    set.notes = readNotes(member(object, "notes"), kMaxStoredSteps / kStepsPerBeat);
    return set;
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
