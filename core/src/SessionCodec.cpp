#include "octet/core/SessionCodec.h"
#include "json_io.h"
#include "octet/core/ExplanationPrompt.h"
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace octet {
namespace {

using namespace jsonio;

constexpr const char* kFormatName = "octet-session";
constexpr std::size_t kMaxBackendsOfTrack = 8; // a file can have any number of names
constexpr int kMaxVersionNumber = 1'000'000'000;
// Leaves room to count up. Other JSON tools also keep these numbers exact.
constexpr std::uint64_t kMaxTrackId = 1ull << 53;

OrderedJson writeExplanation(const Explanation& explanation) {
    return {{"soundDesign", explanation.soundDesign},
            {"composition", explanation.composition},
            {"model", explanation.model},
            {"isOutdated", explanation.isOutdated}};
}

OrderedJson writeVersion(const TrackVersion& version) {
    OrderedJson object{{"number", version.number},
                       {"prompt", version.prompt},
                       {"backend", version.backendId},
                       {"provider", version.provider},
                       {"model", version.model},
                       {"origin", name(version.origin)},
                       {"part", writeSessionPart(version.part)}};
    if (version.modelNotes) // optional: only after a change of a note
        object["modelNotes"] = writeNoteSet(*version.modelNotes);
    if (version.adaptedFrom) // optional: only an adapted version
        object["adaptedFrom"] = *version.adaptedFrom;
    if (version.explanation) // optional: only after a request of the user (F12)
        object["explanation"] = writeExplanation(*version.explanation);
    return object;
}

/// True if a version is not an example. It is possible that no such version played, because its load failed.
bool hasOwnSound(const std::vector<TrackVersion>& versions) {
    return std::any_of(versions.begin(), versions.end(),
                       [](const TrackVersion& v) { return v.origin != VersionOrigin::example; });
}

OrderedJson writeTrack(const Track& track) {
    OrderedJson object{{"id", track.id},         {"slot", track.slot},
                       {"prompt", track.prompt}, {"volume", track.volume},
                       {"pan", track.pan},       {"mute", track.mute},
                       {"solo", track.solo},     {"currentVersion", track.currentVersion}};
    if (!track.matchHarmony) // optional: only the choice of the user
        object["matchHarmony"] = false;
    if (track.adapt) // optional: a track before its first sound has no value
        object["adapt"] = *track.adapt;
    else if (hasOwnSound(track.versions)) // without this null, the reader thinks that the file is old
        object["adapt"] = nullptr;
    if (track.keepComposition) // optional: only the choice of the user
        object["keepComposition"] = true;
    auto versions = OrderedJson::array();
    for (const TrackVersion& version : track.versions)
        versions.push_back(writeVersion(version));
    object["versions"] = std::move(versions);
    if (!track.shownVersions.empty()) // optional: a session with one backend does not have it
        object["shown"] = track.shownVersions;
    return object;
}

VersionOrigin readOrigin(const Json& value) {
    const std::string text = readText(value, kMaxNameLength);
    for (const auto origin : {VersionOrigin::example, VersionOrigin::preset, VersionOrigin::generated,
                              VersionOrigin::repaired})
        if (text == name(origin))
            return origin;
    return VersionOrigin::imported;
}

std::string readBackendId(const Json& version, const Session& session) {
    std::string id = readText(member(version, "backend"), kMaxNameLength);
    return id.empty() ? session.backendId : id;
}

/// An explanation without its two texts is not an explanation. The answer of a model has the same limits.
std::optional<Explanation> readExplanation(const Json& object) {
    Explanation explanation;
    explanation.soundDesign = readText(member(object, "soundDesign"), kMaxExplanationCharacters);
    explanation.composition = readText(member(object, "composition"), kMaxExplanationCharacters);
    explanation.model = readText(member(object, "model"), kMaxNameLength);
    explanation.isOutdated = member(object, "isOutdated") == true;
    if (isBlank(explanation.soundDesign) || isBlank(explanation.composition))
        return std::nullopt;
    return explanation;
}

TrackVersion readVersion(const Json& object, const Session& session, int formatVersion, int previousNumber) {
    TrackVersion version;
    const int lowest = previousNumber + 1; // numbers are ascending and unique
    version.number = readInteger(member(object, "number"), lowest, kMaxVersionNumber).value_or(lowest);
    version.prompt = readPrompt(member(object, "prompt"));
    version.backendId = readBackendId(object, session);
    version.provider = readText(member(object, "provider"), kMaxNameLength);
    version.model = readText(member(object, "model"), kMaxNameLength);
    version.origin = readOrigin(member(object, "origin"));
    version.part = readSessionPart(member(object, "part"), formatVersion, session.bars, session.scale);
    if (const Json& notes = member(object, "modelNotes"); notes.is_object() && formatVersion >= 2)
        version.modelNotes = readNoteSet(notes, version.part);
    if (const Json& prompt = member(object, "adaptedFrom"); prompt.is_string())
        version.adaptedFrom = readPrompt(prompt);
    version.explanation = readExplanation(member(object, "explanation"));
    return version;
}

/// Keeps the newest versions of each backend (G9, S3). The current version stays also if it is older, because
/// it is what plays: then the oldest of the others goes. A currentVersion that is out of range becomes the
/// newest version. -1 is a correct value. Without the limit of the backends, a small file with many names would
/// become a session that is too large to save.
void readVersions(Track& track, const Json& object, const Session& session, int formatVersion) {
    const Json& list = member(object, "versions");
    if (!list.is_array())
        return;
    const auto saved = readInteger(member(object, "currentVersion"), -1, static_cast<int>(list.size()) - 1);

    std::vector<const Json*> usable;
    int current = -1;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!member(list[i], "part").is_object())
            continue;
        if (saved && *saved == static_cast<int>(i))
            current = static_cast<int>(usable.size());
        usable.push_back(&list[i]);
    }
    const int count = static_cast<int>(usable.size());
    if (current < 0 && saved != -1)
        current = count - 1;

    std::vector<bool> keeps(usable.size());
    std::map<std::string, int> kept;
    const auto keep = [&](int index) {
        const auto place = static_cast<std::size_t>(index);
        const std::string backend = readBackendId(*usable[place], session);
        if (!keeps[place] && (kept.contains(backend) || kept.size() < kMaxBackendsOfTrack))
            keeps[place] = kept[backend]++ < kMaxVersions;
    };
    if (current >= 0)
        keep(current);
    for (int i = count - 1; i >= 0; --i)
        keep(i);

    for (int i = 0; i < count; ++i) {
        if (!keeps[static_cast<std::size_t>(i)])
            continue;
        if (i == current)
            track.currentVersion = static_cast<int>(track.versions.size());
        const int previousNumber = track.versions.empty() ? 0 : track.versions.back().number;
        track.versions.push_back(
            readVersion(*usable[static_cast<std::size_t>(i)], session, formatVersion, previousNumber));
    }
}

/// Ignores each entry that does not fit the versions (S4). -1 is correct if the backend has a version.
void readShownVersions(Track& track, const Json& object) {
    for (const TrackVersion& version : track.versions) {
        const Json& shown = member(object, version.backendId.c_str());
        if (const auto number = readInteger(shown, -1, kMaxVersionNumber);
            number && (*number == -1 || *number == version.number))
            track.shownVersions[version.backendId] = *number;
    }
}

std::uint64_t readId(const Json& value) {
    const auto id = value.is_number_unsigned() ? value.get<std::uint64_t>() : 0;
    return id <= kMaxTrackId ? id : 0;
}

/// null tells that the track had no first sound yet. A file from before F4 does not have the member. Its
/// track had its first sound if it has a version that is not an example.
std::optional<bool> readAdapt(const Json& track, const std::vector<TrackVersion>& versions) {
    const Json& value = member(track, "adapt");
    if (value.is_boolean())
        return value.get<bool>();
    const bool isUnset = value.is_null() && track.contains("adapt");
    return !isUnset && hasOwnSound(versions) ? std::optional(true) : std::nullopt;
}

/// Sets id 0 or slot -1 if the value is bad or an earlier track has it. assignMissing() repairs them.
Track readTrack(const Json& object, const Session& session, int formatVersion) {
    Track track;
    const auto slotIsUsed = [&](int slot) {
        return std::any_of(session.tracks.begin(), session.tracks.end(),
                           [&](const Track& t) { return t.slot == slot; });
    };
    track.id = readId(member(object, "id"));
    if (session.find(track.id) != nullptr)
        track.id = 0;
    track.slot = readInteger(member(object, "slot"), 0, kMaxTracks - 1).value_or(-1);
    if (slotIsUsed(track.slot))
        track.slot = -1;
    track.prompt = readPrompt(member(object, "prompt"));
    track.volume = readNumber(member(object, "volume"), 0.8, 0.0, 1.0);
    track.pan = readNumber(member(object, "pan"), 0.0, -1.0, 1.0);
    track.mute = member(object, "mute") == true;
    track.solo = member(object, "solo") == true;
    track.matchHarmony = member(object, "matchHarmony") != false;
    track.keepComposition = member(object, "keepComposition") == true;
    readVersions(track, object, session, formatVersion);
    track.adapt = readAdapt(object, track.versions);
    readShownVersions(track, member(object, "shown"));
    return track;
}

/// Runs after all tracks are read, so that a repaired track never takes the id or slot of a correct one.
void assignMissing(Session& session, std::uint64_t savedNextId) {
    session.nextTrackId = std::max<std::uint64_t>(savedNextId, 1);
    for (const Track& track : session.tracks)
        session.nextTrackId = std::max(session.nextTrackId, track.id + 1);
    for (Track& track : session.tracks) {
        if (track.id == 0)
            track.id = session.nextTrackId++;
        if (track.slot < 0)
            track.slot = session.freeSlot();
    }
}

Session readSession(const Json& object, int formatVersion) {
    Session session;
    session.tempo = readNumber(member(object, "tempo"), 120.0, kMinTempo, kMaxTempo);
    session.scale = readScale(member(object, "key"), {});
    session.bars = readBars(member(object, "bars"), 4);
    if (auto backend = readText(member(object, "backend"), kMaxNameLength); !backend.empty())
        session.backendId = std::move(backend);

    if (const Json& tracks = member(object, "tracks"); tracks.is_array())
        for (const Json& track : tracks)
            if (track.is_object() && session.tracks.size() < static_cast<std::size_t>(kMaxTracks))
                session.tracks.push_back(readTrack(track, session, formatVersion));
    assignMissing(session, readId(member(object, "nextTrackId")));
    return session;
}

SessionLoadResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

SessionLoadResult loadSessionText(std::string_view text) {
    if (text.size() > kMaxSessionTextBytes)
        return failure("The session is too large.");
    std::string error;
    const auto object = parseJson(text, error);
    if (!object)
        return failure(error);
    const Json& version = member(*object, "version");
    if (member(*object, "format") != kFormatName || !version.is_number())
        return failure("This is not a GrooveLM session.");
    if (version.get<double>() > kSessionFormatVersion)
        return failure("A newer version of GrooveLM made this session. Update GrooveLM to open it.");
    const auto formatVersion = readInteger(version, 1, kSessionFormatVersion);
    if (!formatVersion)
        return failure("This session has an unknown format version.");
    return {readSession(*object, *formatVersion), {}};
}

} // namespace

std::string saveSession(const Session& session) {
    OrderedJson object{{"format", kFormatName},
                       {"version", kSessionFormatVersion},
                       {"tempo", session.tempo},
                       {"key", writeScale(session.scale)},
                       {"bars", session.bars},
                       {"backend", session.backendId},
                       {"nextTrackId", session.nextTrackId}};
    auto tracks = OrderedJson::array();
    for (const Track& track : session.tracks)
        tracks.push_back(writeTrack(track));
    object["tracks"] = std::move(tracks);
    return toText(object);
}

SessionLoadResult loadSession(std::string_view text) {
    try {
        return loadSessionText(text);
    } catch (const std::exception&) { // for example, no memory
        return failure("The session could not be read.");
    }
}

} // namespace octet
