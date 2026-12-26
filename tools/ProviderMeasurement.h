// Measures a model provider with the code of the app: how many tracks pass the check (Q4) and the time of a
// generation (Q3). octet_generate uses it with a real provider, the tests use it with a fake one.
#pragma once
#include "octet/core/AudioReference.h"
#include "octet/core/Backend.h"
#include "octet/core/Model.h"
#include "octet/core/ModelProvider.h"
#include "octet/core/Scale.h"
#include "octet/http/HttpTransport.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet {

// The gate of phase 2 (Q4). The time (Q3) is not a part of it.
inline constexpr int kGateFirstTryPercent = 80;
inline constexpr int kGateAfterRepairPercent = 95;
inline constexpr int kGatePrompts = 60; // quality/prompts.tsv and quality/prompts-gate.tsv
inline constexpr std::string_view kGateProvider = "claude-api"; // ModelProvider::id
inline constexpr std::string_view kGateModel = "claude-opus-5-6";

// The requests of one prompt: one reads the prompt, one writes the part, and one repairs it. A provider can
// also repeat a request after a problem of the service.
inline constexpr int kMinRequestsPerPrompt = 2;
inline constexpr int kMaxRequestsPerPrompt = 3;

struct PromptRow {
    std::string number; // also the name of the files, for example "01"
    std::string group;
    double tempo = 120.0;
    Scale scale;
    std::string prompt;
    std::string file; // the name of its file, for the report
};

/// Reads the format of quality/prompts.tsv: number, group, tempo, root, mode and prompt, with tabs between
/// them. A first line with the names of the columns is optional. Throws std::runtime_error with the line.
std::vector<PromptRow> readPrompts(std::string_view text);
/// The prompts of all files. A number can be there only one time, because it is the name of the results.
/// Throws std::runtime_error.
std::vector<PromptRow> readPromptFiles(const std::vector<std::filesystem::path>&);

// --- the limit for the requests ---

/// As the provider reports them.
struct TokenUse {
    std::int64_t input = 0; // without the tokens of the cache
    std::int64_t cacheWrite = 0;
    std::int64_t cacheRead = 0;
    std::int64_t output = 0;
    double dollars = 0.0; // 0: the provider does not tell the price
};

/// Counts the requests of a run and refuses all requests after the limit, because each request costs money.
/// Any thread.
class RequestMeter {
public:
    explicit RequestMeter(int limit) : limit_(limit) {}
    int limit() const { return limit_; }
    int sent() const;
    bool hasRoomFor(int requests) const;
    /// Call it before each request. False: do not send it.
    bool take();
    bool hasRefused() const;
    void addTokens(const std::string& model, const TokenUse&);
    std::map<std::string, TokenUse> tokens() const; // by model

private:
    const int limit_;
    mutable std::mutex mutex_;
    int sent_ = 0;
    bool hasRefused_ = false;
    std::map<std::string, TokenUse> tokens_;
};

/// For a provider with an API: counts the requests on their way to the network, so a request that the
/// provider repeats counts again. Only POST counts, because the other requests do not go to a model. Reads
/// the tokens from the answers.
std::shared_ptr<HttpTransport> meterTransport(std::shared_ptr<HttpTransport>, std::shared_ptr<RequestMeter>);
/// For a provider without HTTP.
std::shared_ptr<ModelProvider> meterProvider(std::shared_ptr<ModelProvider>, std::shared_ptr<RequestMeter>);

// --- the measurement ---

/// The phases in which the user waits.
enum class WaitPhase { reading, writing, checking, repairing, loading };
inline constexpr int kWaitPhaseCount = 5;

struct MeasuredTrack {
    enum class Check {
        none, // there was no part to check, for example because the provider had an error
        pass,
        fail
    };

    PromptRow row;
    /// A knob that does nothing (K7) is a failure, although the part plays. An answer that the provider asked
    /// for again (ModelAnswer::isRepeated) is a failure also, and the second answer is the one repair.
    Check first = Check::none;
    Check repair = Check::none;
    std::string firstProblem; // why the first check failed
    /// The knobs that do nothing, for each knob page (F7): of the first part, and of the part that plays at
    /// the end. A part that fails the check does not have this result.
    std::array<int, kKnobPages.size()> firstSilentKnobs{};
    std::array<int, kKnobPages.size()> lastSilentKnobs{};
    bool plays = false;       // the track is ready. It can have a knob that does nothing
    std::string message;      // what the user reads on the track at the end
    std::string model;        // which wrote the part that plays at the end
    bool usedAudio = false;   // the model that wrote the first part also got the clip as audio (F5)
    /// From Generate to the first part that plays. A part with a silent knob plays before its repair (K7).
    std::optional<double> secondsToFirst;
    double seconds = 0.0; // from Generate to the end, with the repair
    /// `repairing` has the check and the load of the repaired part also if a version plays at that time.
    std::array<double, kWaitPhaseCount> phases{};
    std::string part; // JSON of the part that plays at the end, or empty
    /// The texts of the model: 0 is the prompt without names, 1 the first part and 2 the repair.
    std::vector<std::string> answers;

    bool passes() const { return first == Check::pass || repair == Check::pass; }
};
std::string_view name(MeasuredTrack::Check);

struct MeasureOptions {
    std::string model; // ModelChoice::id
    int parallel = 1;  // generations at the same time
    /// The meter of the provider. The run stops when it has no room for the next prompt. Null: no limit.
    std::shared_ptr<const RequestMeter> meter;

    // The audio clip of all prompts (F5), with the same meaning as in the app.
    std::shared_ptr<const AudioResult> audio{}; // null: no clip
    AudioMode audioMode = AudioMode::match;
    bool sendsAudio = false; // false: the model gets only the measured values
};

struct MeasureResult {
    std::vector<MeasuredTrack> tracks; // in the sequence of the rows
    /// Why the run is not complete, or empty. The rest of the prompts then costs no requests: the provider
    /// needs the user, it did not answer three times in sequence, or the run is at its limit of requests.
    std::string stopReason;
    bool isComplete() const { return stopReason.empty(); }
};

/// Generates one track in a new session for each row. `onTrack` gets each track when it is complete.
MeasureResult measureProvider(BackendRegistry&, std::shared_ptr<ModelProvider>, const std::vector<PromptRow>&,
                              const MeasureOptions&,
                              const std::function<void(const MeasuredTrack&)>& onTrack);

// --- the report ---

struct MeasureSummary {
    int count = 0;
    int firstPasses = 0;
    int passes = 0; // after one repair at most
    int playing = 0;
    int withoutAnswer = 0; // the provider gave no part. They are not a pass
    struct Time {
        double median = 0.0;
        double slow = 0.0; // 90 % of the tracks needed this time at most
    };
    // Only of the tracks that play.
    Time toFirst; // until the first part plays
    Time toEnd;

    bool meetsTargets() const {
        return count > 0 && 100 * firstPasses >= kGateFirstTryPercent * count &&
               100 * passes >= kGateAfterRepairPercent * count;
    }
};
MeasureSummary summarize(const std::vector<MeasuredTrack>&);

struct MeasuredRun {
    std::string provider;        // ModelProvider::id
    std::string model;           // ModelChoice::id
    std::vector<PromptRow> rows; // all prompts of the run, also if it stopped
    MeasureResult result;
    bool hasAudio = false; // the prompts had an audio clip (F5)
};
/// Why the run cannot be the gate, in full sentences, or empty: it is not complete, or it has a different
/// provider, model or number of prompts, or an audio clip.
std::string gateProblem(const MeasuredRun&);
/// A track of a different model counts as a failure here, but not in the rates of the report.
bool passesGate(const MeasuredRun&);
/// For the user: one line for each file with prompts, one line for all, the silent knobs of each knob page,
/// and the gate.
std::string describe(const MeasuredRun&);
std::string describe(const RequestMeter&); // the requests and the tokens

inline constexpr const char* kResultsFile = "results.tsv";
/// Finds a folder that has results or that nobody can write into, before a request costs money. Leaves no
/// file in it, so the same folder works again if the run does not start. Throws std::runtime_error.
void checkOutputFolder(const std::filesystem::path&);
/// The text of kResultsFile.
std::string resultsTable(const std::vector<MeasuredTrack>&);
/// Writes NN.json and raw/NN-0.json to raw/NN-2.json. Throws std::runtime_error.
void saveTrack(const std::filesystem::path& folder, const MeasuredTrack&);
void saveText(const std::filesystem::path& file, std::string_view text);

} // namespace octet
