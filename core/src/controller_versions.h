// Rules for the version list of a track (G9, S3, S4). No engine and no threads.
#pragma once
#include "octet/core/Model.h"
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace octet {

/// Index of the version with that number, or -1.
inline int indexOfVersion(const Track& track, int number) {
    const auto found = std::find_if(track.versions.begin(), track.versions.end(),
                                    [&](const TrackVersion& v) { return v.number == number; });
    return found == track.versions.end() ? -1 : static_cast<int>(found - track.versions.begin());
}

/// Adds the version with the next number, but does not make it current. If the backend of the version already
/// has the highest number of versions, its oldest one that nobody needs goes. The current version and those
/// with a number in `inUse` stay. `inUse` must be much shorter than kMaxVersions. The versions of other
/// backends stay (S3). Returns the index of the new version.
inline int addVersion(Track& track, TrackVersion version, const std::vector<int>& inUse = {}) {
    auto& versions = track.versions;
    version.number = versions.empty() ? 1 : versions.back().number + 1;
    const auto isSameBackend = [&](const TrackVersion& v) { return v.backendId == version.backendId; };
    while (std::count_if(versions.begin(), versions.end(), isSameBackend) >= kMaxVersions) {
        const auto oldest = std::find_if(versions.begin(), versions.end(), [&](const TrackVersion& v) {
            return isSameBackend(v) && &v != track.current() &&
                   std::find(inUse.begin(), inUse.end(), v.number) == inUse.end();
        });
        const int index = static_cast<int>(oldest - versions.begin());
        versions.erase(oldest);
        if (track.currentVersion > index)
            --track.currentVersion;
    }
    versions.push_back(std::move(version));
    return static_cast<int>(versions.size()) - 1;
}

/// Index of the version with the highest number of that backend, or -1.
inline int latestVersionOf(const Track& track, const std::string& backendId) {
    int index = static_cast<int>(track.versions.size()) - 1;
    while (index >= 0 && track.versions[static_cast<std::size_t>(index)].backendId != backendId)
        --index;
    return index;
}

/// Call it before the session leaves the backend. Track::shownVersions then has the version to show when the
/// session comes back (S4). There is no entry if showVersionOf() finds the same version without it.
inline void rememberShownVersion(Track& track, const std::string& backendId) {
    track.shownVersions.erase(backendId);
    const int latest = latestVersionOf(track, backendId);
    const TrackVersion* current = track.current();
    if (latest < 0 || track.currentVersion == latest)
        return;
    if (current == nullptr)
        track.shownVersions[backendId] = -1;
    else if (current->backendId == backendId)
        track.shownVersions[backendId] = current->number;
}

/// Makes the remembered version current, and forgets it: from now on, currentVersion has this information.
/// Without a memory, the current version stays if it is from that backend, or else the latest version of that
/// backend becomes current. If the track has no version of that backend, the current version does not change,
/// so the track keeps its title and notes (S3).
inline void showVersionOf(Track& track, const std::string& backendId) {
    const auto isUsable = [&](int index) {
        return index >= 0 && track.versions[static_cast<std::size_t>(index)].backendId == backendId;
    };
    if (const auto entry = track.shownVersions.extract(backendId)) {
        const int index = indexOfVersion(track, entry.mapped());
        if (isUsable(index) || entry.mapped() == -1) {
            track.currentVersion = index;
            return;
        }
    }
    if (track.current() != nullptr && isUsable(track.currentVersion))
        return;
    if (const int latest = latestVersionOf(track, backendId); latest >= 0)
        track.currentVersion = latest;
}

} // namespace octet
