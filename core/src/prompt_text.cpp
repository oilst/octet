#include "prompt_text.h"
#include <algorithm>
#include <cmath>
#include <compare>
#include <locale>
#include <map>
#include <set>
#include <utility>

namespace octet::prompttext {
namespace {

constexpr std::size_t kMaxOtherPromptBytes = 200;

std::string noteWithOctave(int pitch) {
    return std::to_string(pitch) + " (" + std::string(noteName(pitch)) + std::to_string(pitch / 12 - 1) + ")";
}

/// Thousandths of a beat, so that times which are equal in the text are also equal here.
struct NoteTime {
    long start = 0;
    long length = 0;
    auto operator<=>(const NoteTime&) const = default;
};

long toThousandths(double beats) {
    return std::lround(beats * 1000.0);
}

/// The line with the notes of one pass (F2). Notes with the same start and the same length are one entry.
std::string describeHarmony(const NoteCycle& cycle) {
    std::map<NoteTime, std::set<int>> chords;
    for (const Note& note : cycle.notes)
        chords[{toThousandths(note.start), std::max(1L, toThousandths(note.duration))}].insert(note.pitch);
    std::string text;
    for (const auto& [time, pitches] : chords) {
        text += (text.empty() ? "" : ", ") + number(static_cast<double>(time.start) / 1000.0) + " " +
                number(static_cast<double>(time.length) / 1000.0);
        char separator = ' ';
        for (const int pitch : pitches)
            text += std::exchange(separator, '+') + std::to_string(pitch);
    }
    return "  Notes, repeated every " + number(cycle.lengthBeats) + " beats: " + text + "\n";
}

/// The model gets only notes that the user hears, and never drums.
bool givesNotes(const Session& session, const Track& track, const TrackVersion& version) {
    return version.backendId == session.backendId && version.part.pitched && isAudible(session, track);
}

/// While all lines together are too long, the longest one goes. Of two equal lines, the later one goes.
void limitHarmony(std::vector<OtherTrack>& tracks) {
    std::size_t size = 0;
    for (const OtherTrack& track : tracks)
        size += track.harmony.size();
    while (size > kMaxHarmonyBytes) {
        const auto longest =
            std::max_element(tracks.rbegin(), tracks.rend(), [](const OtherTrack& a, const OtherTrack& b) {
                return a.harmony.size() < b.harmony.size();
            });
        size -= longest->harmony.size();
        longest->harmony.clear();
        longest->isAboveLimit = true;
    }
}

/// After an adaptation (F4), the last prompt alone tells nothing, for example "darker".
std::string describePromptOfOther(const TrackVersion& version) {
    const auto part = [](const char* start, const std::string& prompt) {
        return prompt.empty() ? std::string() : start + quote(cut(prompt, kMaxOtherPromptBytes));
    };
    if (!version.adaptedFrom)
        return part(", prompt ", version.prompt);
    return part(", prompt ", *version.adaptedFrom) +
           part(version.adaptedFrom->empty() ? ", changed with " : ", then changed with ", version.prompt);
}

} // namespace

std::string cut(std::string_view text, std::size_t maxBytes) {
    if (text.size() <= maxBytes)
        return std::string(text);
    while (maxBytes > 0 && (static_cast<unsigned char>(text[maxBytes]) & 0xC0u) == 0x80u)
        --maxBytes;
    return std::string(text.substr(0, maxBytes));
}

std::string quote(std::string_view text) {
    return Json(text).dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::ostringstream makeNumberStream() {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    return stream;
}

std::string number(double value) {
    std::ostringstream stream = makeNumberStream();
    stream << value;
    return stream.str();
}

double roundNumber(double value) {
    std::istringstream stream(number(value));
    stream.imbue(std::locale::classic());
    stream >> value;
    return value;
}

OrderedJson exactNumber(double value) {
    constexpr double kMaxWhole = 1e15;
    const bool isWhole = std::abs(value) < kMaxWhole && value == std::floor(value);
    return isWhole ? OrderedJson(static_cast<std::int64_t>(value)) : OrderedJson(value);
}

std::string scaleNotes(const Scale& scale) {
    std::string text;
    for (const int interval : intervals(scale.type))
        text += (text.empty() ? "" : " ") + std::string(noteName(scale.root + interval));
    return text;
}

std::string describeNotes(const Part& part, const Session& session) {
    const NoteCycle cycle = makeNoteCycle(part, session.scale, session.bars);
    std::string text = std::to_string(cycle.notes.size()) + " notes in " +
                       displayLength(playedSteps(part, session.bars));
    std::set<int> pitches;
    for (const Note& note : cycle.notes)
        pitches.insert(note.pitch);
    if (pitches.empty())
        return text;
    if (part.pitched)
        return text + ", pitched, MIDI notes from " + noteWithOctave(*pitches.begin()) + " to " +
               noteWithOctave(*pitches.rbegin());
    text += ", drums or sounds without a pitch, General MIDI drum numbers";
    for (const int pitch : pitches)
        text += " " + std::to_string(pitch);
    return text;
}

std::optional<Json> findObject(std::string_view answer) {
    const auto start = answer.find('{');
    const auto end = answer.rfind('}');
    if (start == std::string_view::npos || end == std::string_view::npos || end < start)
        return std::nullopt;
    std::string error;
    return jsonio::parseJson(answer.substr(start, end - start + 1), error);
}

std::vector<OtherTrack> findOtherTracks(const Session& session, const Track& track, bool hasNotes) {
    std::vector<OtherTrack> result;
    for (const Track& other : session.tracks) {
        const TrackVersion* version = other.id == track.id ? nullptr : other.current();
        if (version == nullptr)
            continue;
        OtherTrack& added = result.emplace_back(OtherTrack{other.slot + 1, version, {}});
        if (!hasNotes || !givesNotes(session, other, *version))
            continue;
        if (const auto cycle = makeNoteCycle(version->part, session.scale, session.bars);
            !cycle.notes.empty())
            added.harmony = describeHarmony(cycle);
    }
    limitHarmony(result);
    return result;
}

std::string describeOtherTracks(const Session& session, const Track& track, bool hasNotes,
                                const OtherTracksIntroduction& introduction, const HarmonyNote& harmonyNote) {
    std::string text;
    bool hasHarmony = false;
    for (const OtherTrack& other : findOtherTracks(session, track, hasNotes)) {
        const TrackVersion* version = other.version;
        const bool showsText = hasExaminedText(*version); // G2
        text += "- " + (showsText ? quote(version->part.title) : "A track without a title") + ": " +
                describeNotes(version->part, session);
        if (showsText)
            text += describePromptOfOther(*version);
        text += '\n' + other.harmony;
        if (const std::string note =
                other.harmony.empty() || !harmonyNote ? "" : harmonyNote(version->part.code);
            !note.empty())
            text += "  " + note + "\n";
        hasHarmony = hasHarmony || !other.harmony.empty();
    }
    if (text.empty())
        return "There are no other tracks.\n";
    return std::string(hasHarmony ? introduction.withNotes : introduction.withoutNotes) + text;
}

OrderedJson writeCycle(const NoteCycle& cycle) {
    auto list = OrderedJson::array();
    for (const Note& note : cycle.notes) {
        double start = roundNumber(note.start);
        if (start >= cycle.lengthBeats) // the parser would remove this note from an answer that repeats it
            start = note.start;
        list.push_back({{"t", exactNumber(start)},
                        {"dur", exactNumber(roundNumber(note.duration))},
                        {"note", note.pitch},
                        {"vel", exactNumber(roundNumber(note.velocity))}});
    }
    return list;
}

std::string describeOrigin(const TrackVersion& version) {
    const std::string& first = version.adaptedFrom ? *version.adaptedFrom : version.prompt;
    if (!hasExaminedText(version) || (first.empty() && version.prompt.empty()))
        return {};
    const std::string last = quote(cut(version.prompt, kMaxPromptBytes));
    if (!version.adaptedFrom || version.prompt.empty()) // without a text, an audio clip changed it (F5)
        return "It was written for the request " + quote(cut(first, kMaxPromptBytes)) + ".\n";
    if (version.adaptedFrom->empty())
        return "It was changed with the request " + last + ".\n";
    return "It was written for the request " + quote(cut(*version.adaptedFrom, kMaxPromptBytes)) +
           " and then changed with the request " + last + ".\n";
}

} // namespace octet::prompttext
