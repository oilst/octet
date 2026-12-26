#include "controller_explanation.h"
#include "controller_versions.h"
#include "octet/core/ExplanationPrompt.h"
#include <utility>

namespace octet {

void Explanations::start(const Session& session, const Track& track, const Backend& backend,
                         Request request) {
    cancel(track.id);
    ModelRequest message;
    message.model = request.model;
    message.system = explanationInstructions();
    message.prompt = explanationRequest(session, track, backend);
    message.schema = explanationSchema();
    const TrackVersion& version = *track.current();
    states_[track.id] = {version.number, Running{request.generation, request.deadline, request.model}, {}};
    requests_.submit(track.id, request.generation, std::move(request.provider), std::move(message),
                     {RequestStep::explain, track.slot + 1, version.part.title});
}

void Explanations::fail(const Track& track, std::string problem) {
    cancel(track.id);
    states_[track.id] = {track.current()->number, std::nullopt, std::move(problem)};
}

bool Explanations::cancel(std::uint64_t trackId) {
    const auto state = states_.extract(trackId);
    if (!state || !state.mapped().running)
        return false;
    requests_.cancel(state.mapped().running->generation);
    return true;
}

bool Explanations::cancelAll() {
    return std::erase_if(states_, [&](const auto& entry) {
               if (entry.second.running)
                   requests_.cancel(entry.second.running->generation);
               return entry.second.running.has_value();
           }) > 0;
}

bool Explanations::stopLate(std::int64_t now) {
    bool found = false;
    for (auto& [id, state] : states_) {
        if (!state.running || now < state.running->deadline)
            continue;
        requests_.cancel(state.running->generation);
        state.running.reset();
        state.problem = "The model did not finish the explanation in 150 seconds. Try again.";
        found = true;
    }
    return found;
}

Explanations::Outcome Explanations::apply(Track& track, const RequestResult& result) {
    const auto found = states_.find(track.id);
    if (found == states_.end() || !found->second.running ||
        found->second.running->generation != result.generation)
        return Outcome::notWanted;
    State& state = found->second;
    const Running request = *std::exchange(state.running, std::nullopt);
    if (!result.answer.error.empty()) {
        state.problem = result.answer.error;
        return Outcome::failed;
    }
    auto explanation = parseExplanation(result.answer.text);
    if (!explanation) {
        state.problem = "The model did not give an explanation that GrooveLM can use. Try again.";
        return Outcome::failed;
    }
    explanation->model = result.answer.model.empty() ? request.model : result.answer.model;
    explanation->isOutdated = request.wasEdited;
    // The version is in the list, because it is in use. See SessionController::Impl::versionsInUse().
    track.versions[static_cast<std::size_t>(indexOfVersion(track, state.version))].explanation =
        std::move(explanation);
    return Outcome::explained;
}

void Explanations::markEdited(Track& track) {
    TrackVersion& version = *track.current();
    if (version.explanation)
        version.explanation->isOutdated = true;
    if (const auto state = states_.find(track.id);
        state != states_.end() && state->second.running && state->second.version == version.number)
        state->second.running->wasEdited = true;
}

int Explanations::explainedVersion(std::uint64_t trackId) const {
    const auto state = states_.find(trackId);
    return state != states_.end() && state->second.running ? state->second.version : 0;
}

std::string Explanations::problem(const Track& track) const {
    const auto state = states_.find(track.id);
    const bool isShown = state != states_.end() && track.current() != nullptr &&
                         track.current()->number == state->second.version;
    return isShown ? state->second.problem : std::string();
}

} // namespace octet
