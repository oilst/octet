// The last requests to a model and their answers, for the debug panel (F13). They are only in memory. The log
// has no keys, because a request has none, and it has no samples of an audio clip.
#pragma once
#include "octet/core/ModelProvider.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

enum class RequestStep {
    names,  // the model reads the prompt and replaces names (G2)
    write,  // the model writes a part
    repair, // the model corrects a part (G6, K7)
    explain // the model explains a version (F12)
};
std::string_view name(RequestStep); // for the user

/// Why there is a request. The track is as it was when the request started.
struct RequestSource {
    RequestStep step = RequestStep::write;
    int trackNumber = 1;    // as the interface shows it
    std::string trackTitle; // empty: the track had no sound
};

enum class RequestState { working, answer, error, cancelled };
std::string_view name(RequestState); // for the user

struct LoggedRequest {
    using Text = std::shared_ptr<const std::string>; // never null

    std::uint64_t number = 0; // unique in the log, ascending
    RequestSource source;
    std::int64_t startedAt = 0; // milliseconds since 1970
    std::string provider;       // the name for the user
    std::string model;          // the name, or the id if the provider does not offer the model
    Text instructions;          // equal texts of different requests are one object
    Text schema;
    Text prompt;
    double clipSeconds = 0.0; // 0: no audio clip
    RequestState state = RequestState::working;
    double seconds = 0.0; // the duration. While the request works, see RequestLog::seconds()
    std::string answer;
    std::string error; // for the user
};

/// All functions can be called from any thread, but not from the audio thread, because the log has a lock.
class RequestLog {
public:
    using Clock = std::int64_t (*)() noexcept; // nanoseconds, as Engine::Clock
    using Entries = std::vector<std::shared_ptr<const LoggedRequest>>;

    static constexpr std::size_t kMaxEntries = 50;
    static constexpr std::size_t kMaxTextBytes = 32'000'000; // of all entries together

    /// Tests can give their own clock.
    explicit RequestLog(Clock = nullptr);

    /// Returns the number for finish().
    std::uint64_t begin(RequestSource, const ModelProvider&, const ModelRequest&);
    /// Nothing occurs if the entry is not in the log any more.
    void finish(std::uint64_t number, const ModelProvider&, const ModelAnswer&, bool isCancelled);
    /// Requests that work stay.
    void clear();

    /// The oldest one is the first. An entry never changes: finish() puts a new one in its place.
    Entries entries() const;
    /// Until now if the request works.
    double seconds(const LoggedRequest&) const;
    /// Increases with each change.
    std::uint64_t revision() const;

private:
    struct Entry {
        std::shared_ptr<const LoggedRequest> request;
        std::int64_t start = 0; // of the clock
    };

    // With mutex_.
    LoggedRequest::Text share(const std::string&, LoggedRequest::Text LoggedRequest::* place) const;
    std::size_t textBytes() const;
    void removeOldEntries();

    const Clock clock_;
    mutable std::mutex mutex_;
    std::deque<Entry> entries_;
    std::uint64_t lastNumber_ = 0;
    std::uint64_t revision_ = 0;
};

/// JSON with one value on each line. A text that is not JSON stays as it is, and also a text that would have
/// more bytes than this limit. A usual answer is much shorter.
inline constexpr std::size_t kMaxIndentedBytes = 2'000'000;
std::string indentedJson(const std::string&);

} // namespace octet
