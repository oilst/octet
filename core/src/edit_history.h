// The changes that the user can take back and do again. No engine and no threads.
#pragma once
#include "octet/core/Model.h"
#include "octet/core/PatternEdit.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace octet {

/// The other state of a version: the one before the change (undo) or after it (redo).
struct OtherPattern {
    std::uint64_t trackId = 0;
    int version = 0;
    PatternData data;
};

/// The other global length. It can be the 8 bars of an old session.
struct OtherBars {
    int bars = 4;
};

/// Redo: this track goes away again.
struct RestoredTrack {
    std::uint64_t trackId = 0;
};

/// Two lists of entries, for undo and for redo. The owner uses an entry and gives back the entry for the
/// opposite direction. `RemovedTrack` has everything that brings a track back.
///
/// Each function with `isUsable` ignores the entries for which it gives false. They stay in the list, for
/// example until the user selects their version. The entries of one version thus keep their order.
template <typename RemovedTrack> class EditHistory {
public:
    using Entry = std::variant<OtherPattern, OtherBars, RemovedTrack, RestoredTrack>;

    /// A new change. The user cannot do the old changes again after it.
    void add(Entry entry) {
        redo_.clear();
        push(std::move(entry));
    }
    /// The same. All changes with one `gesture` number, except 0, are one entry if no other change is between
    /// them. The first one has the state that comes back.
    void add(OtherPattern entry, std::uint64_t gesture) {
        redo_.clear();
        if (startOf(entry, gesture) != nullptr)
            return;
        push(std::move(entry));
        newestGesture_ = gesture;
    }
    /// The state from before the first change of this gesture, if the change of `next` continues it. If not,
    /// null. The next call of a function that is not const makes the pointer invalid.
    const PatternData* startOf(const OtherPattern& next, std::uint64_t gesture) const {
        const auto* newest = undo_.empty() ? nullptr : std::get_if<OtherPattern>(&undo_.back());
        const bool continues = gesture != 0 && gesture == newestGesture_ && newest != nullptr &&
                               newest->trackId == next.trackId && newest->version == next.version;
        return continues ? &newest->data : nullptr;
    }
    /// The changes of the last gesture took back each other.
    void dropNewest() {
        undo_.pop_back();
        newestGesture_ = 0;
    }

    template <typename IsUsable> bool canUndo(const IsUsable& isUsable) const {
        return std::any_of(undo_.begin(), undo_.end(), isUsable);
    }
    template <typename IsUsable> bool canRedo(const IsUsable& isUsable) const {
        return std::any_of(redo_.begin(), redo_.end(), isUsable);
    }
    /// The newest usable entry. After its use, call addForRedo().
    template <typename IsUsable> std::optional<Entry> takeUndo(const IsUsable& isUsable) {
        newestGesture_ = 0;
        return take(undo_, isUsable);
    }
    /// The same. After its use, call addForUndo().
    template <typename IsUsable> std::optional<Entry> takeRedo(const IsUsable& isUsable) {
        return take(redo_, isUsable);
    }
    void addForRedo(Entry entry) { redo_.push_back(std::move(entry)); }
    void addForUndo(Entry entry) { push(std::move(entry)); }

    bool hasRemovedTrack() const { return std::any_of(undo_.begin(), undo_.end(), isRemovedTrack); }
    /// The last removed track, also if there are newer entries.
    std::optional<RemovedTrack> takeRemovedTrack() {
        std::optional<Entry> entry = take(undo_, isRemovedTrack);
        return entry ? std::optional(std::get<RemovedTrack>(std::move(*entry))) : std::nullopt;
    }

    void clear() {
        undo_.clear();
        redo_.clear();
        newestGesture_ = 0;
    }

private:
    static constexpr std::size_t kMaxEntries = 100;
    static constexpr std::ptrdiff_t kMaxRemovedTracks = kMaxTracks; // they have all their versions

    static bool isRemovedTrack(const Entry& entry) { return std::holds_alternative<RemovedTrack>(entry); }

    void push(Entry entry) {
        undo_.push_back(std::move(entry));
        newestGesture_ = 0;
        if (std::count_if(undo_.begin(), undo_.end(), isRemovedTrack) > kMaxRemovedTracks)
            undo_.erase(std::find_if(undo_.begin(), undo_.end(), isRemovedTrack));
        if (undo_.size() > kMaxEntries)
            undo_.erase(undo_.begin());
    }

    template <typename IsUsable>
    static std::optional<Entry> take(std::vector<Entry>& list, const IsUsable& isUsable) {
        const auto newest = std::find_if(list.rbegin(), list.rend(), isUsable);
        if (newest == list.rend())
            return std::nullopt;
        std::optional<Entry> entry(std::move(*newest));
        list.erase(std::next(newest).base());
        return entry;
    }

    std::vector<Entry> undo_; // the newest one is the last one
    std::vector<Entry> redo_; // the same
    std::uint64_t newestGesture_ = 0; // of the last entry in undo_, or 0
};

} // namespace octet
