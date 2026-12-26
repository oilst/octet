// The explanations of the SessionController (F12). They do not depend on the changes of a track: the track
// plays, and a generation can run at the same time.
#pragma once
#include "controller_requests.h"
#include "octet/core/Backend.h"
#include "octet/core/Model.h"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace octet {

/// One request at most for each track. A result goes to the version that the request explains, also if the
/// user selected a different one.
class Explanations {
public:
    explicit Explanations(RequestThreads& requests) : requests_(requests) {}

    struct Request {
        std::uint64_t generation = 0; // as in Job
        std::shared_ptr<ModelProvider> provider;
        std::string model;
        std::int64_t deadline = 0; // G10, of the clock
    };
    /// Explains the current version of the track, which must have one. Stops the request before.
    void start(const Session&, const Track&, const Backend&, Request);
    /// The problem of the last request for the current version, in one or more sentences.
    void fail(const Track&, std::string problem);
    /// Stops the request, and forgets the problem. Returns false if there was no request.
    bool cancel(std::uint64_t trackId);
    /// Stops all requests. The problems stay. Returns true if there was a request.
    bool cancelAll();
    /// Stops each request that is too old. Returns true if there was one.
    bool stopLate(std::int64_t now);

    enum class Outcome {
        notWanted, // no request waits for this answer
        failed,
        explained // the version has the new explanation
    };
    Outcome apply(Track&, const RequestResult&);
    /// The user changed the current version, so its explanation is out of date. The answer that comes later
    /// is also about the version from before the change.
    void markEdited(Track&);

    /// The version that the model explains now, or 0.
    int explainedVersion(std::uint64_t trackId) const;
    /// Of the current version, or an empty text.
    std::string problem(const Track&) const;

private:
    struct Running {
        std::uint64_t generation = 0;
        std::int64_t deadline = 0;
        std::string model;
        bool wasEdited = false;
    };
    struct State {
        int version = 0; // of the request or of the problem
        std::optional<Running> running;
        std::string problem;
    };

    RequestThreads& requests_;
    std::map<std::uint64_t, State> states_; // by the id of the track
};

} // namespace octet
