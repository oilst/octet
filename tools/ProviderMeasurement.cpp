#include "ProviderMeasurement.h"
#include "octet/core/PartJson.h"
#include "octet/core/SessionController.h"
#include "octet/http/sse_parser.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>

namespace octet {
namespace {

namespace fs = std::filesystem;
using Check = MeasuredTrack::Check;
using SteadyClock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds kPollTime{2};
constexpr int kMaxFailuresInSequence = 3;
constexpr std::size_t kColumns = 6;

// The words that the core puts around the problem in a repair request, and in the message about a knob that
// does nothing. The controller does not report a first failure, so this is the only source. A test compares
// them with the real texts.
constexpr std::string_view kProblemStart = "GrooveLM reported this problem:\n";
constexpr std::string_view kProblemEnd = "\n\nYour previous answer was:\n";
constexpr std::string_view kSilentKnob = "does not change the sound";
constexpr std::string_view kSilentKnobs = "These knobs do not change the sound: "; // F7
constexpr const char* kNotUsable = "The first answer had no usable format.";

// --- the prompts ---

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    for (;;) {
        const std::size_t end = text.find(separator);
        parts.emplace_back(text.substr(0, end));
        if (end == std::string_view::npos)
            return parts;
        text.remove_prefix(end + 1);
    }
}

std::optional<int> readRoot(std::string_view text) {
    for (int root = 0; root < 12; ++root)
        if (noteName(root) == text)
            return root;
    return std::nullopt;
}

/// The number is a part of file names.
bool isFileNumber(std::string_view text) {
    return !text.empty() && text.size() <= 6 &&
           std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

/// Returns the problem, or an empty text.
std::string readRow(std::string_view line, PromptRow& row) {
    const auto columns = split(line, '\t');
    if (columns.size() != kColumns)
        return "It needs six columns with tabs between them: number, group, tempo, root, mode and prompt.";
    if (!isFileNumber(columns[0]))
        return "The first column must be a number.";
    int tempo = 0;
    const std::string& digits = columns[2];
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), tempo);
    if (error != std::errc() || end != digits.data() + digits.size() || tempo < kMinTempo ||
        tempo > kMaxTempo)
        return "The tempo must be a whole number from 60 to 180.";
    const auto root = readRoot(columns[3]);
    const auto mode = scaleTypeFromName(columns[4]);
    if (!root || !mode)
        return "The scale \"" + columns[3] + " " + columns[4] + "\" is not known.";
    if (columns[5].find_first_not_of(' ') == std::string::npos)
        return "The prompt is empty.";
    row = {columns[0], columns[1], static_cast<double>(tempo), {*root, *mode}, columns[5], {}};
    return {};
}

// --- the limit for the requests ---

std::string limitReached(const RequestMeter& meter) {
    return "The limit of " + std::to_string(meter.limit()) +
           " requests stopped the run. Use a larger number for --max-requests.";
}

/// Changes the target only if the usage has this number.
template <typename Number> void readNumber(const nlohmann::json& usage, const char* key, Number& target) {
    if (const auto value = usage.find(key); value != usage.end() && value->is_number())
        target = value->get<Number>();
}

/// Reads the tokens from the events of one answer. The Claude API and OpenRouter have different names for
/// them. Later events have the numbers for the complete answer, so they replace the numbers before.
class UsageReader {
public:
    void feed(std::string_view piece) { parser_.feed(piece); }
    void addTo(RequestMeter& meter) const {
        if (hasUsage_)
            meter.addTokens(model_, use_);
    }

private:
    void readEvent(const std::string& data) {
        if (data.find("\"model\"") == std::string::npos && data.find("\"usage\"") == std::string::npos)
            return;
        const auto event = nlohmann::json::parse(data, nullptr, false);
        if (!event.is_object())
            return;
        readObject(event);
        if (const auto message = event.find("message"); message != event.end() && message->is_object())
            readObject(*message);
    }
    void readObject(const nlohmann::json& object) {
        if (const auto model = object.find("model"); model != object.end() && model->is_string())
            model_ = model->get<std::string>();
        const auto usage = object.find("usage");
        if (usage == object.end() || !usage->is_object())
            return;
        hasUsage_ = true;
        readNumber(*usage, "input_tokens", use_.input);
        readNumber(*usage, "cache_creation_input_tokens", use_.cacheWrite);
        readNumber(*usage, "cache_read_input_tokens", use_.cacheRead);
        readNumber(*usage, "output_tokens", use_.output);
        readOpenRouter(*usage);
    }
    /// `prompt_tokens` includes the tokens of the cache.
    void readOpenRouter(const nlohmann::json& usage) {
        readNumber(usage, "completion_tokens", use_.output);
        readNumber(usage, "cost", use_.dollars);
        if (!usage.contains("prompt_tokens"))
            return;
        readNumber(usage, "prompt_tokens", use_.input);
        if (const auto details = usage.find("prompt_tokens_details");
            details != usage.end() && details->is_object()) {
            readNumber(*details, "cached_tokens", use_.cacheRead);
            readNumber(*details, "cache_write_tokens", use_.cacheWrite);
        }
        use_.input = std::max<std::int64_t>(0, use_.input - use_.cacheRead - use_.cacheWrite);
    }

    SseParser parser_{[this](const std::string& data) { readEvent(data); }};
    std::string model_;
    TokenUse use_;
    bool hasUsage_ = false;
};

class MeteredTransport final : public HttpTransport {
public:
    MeteredTransport(std::shared_ptr<HttpTransport> transport, std::shared_ptr<RequestMeter> meter)
        : transport_(std::move(transport)), meter_(std::move(meter)) {}

    HttpResponse send(const HttpRequest& request, const std::function<void(std::string_view)>& onData,
                      CancelToken& token) override {
        if (request.method != "POST")
            return transport_->send(request, onData, token);
        if (!meter_->take())
            return {0, limitReached(*meter_), {}};
        UsageReader usage;
        HttpResponse response = transport_->send(
            request,
            [&](std::string_view piece) {
                usage.feed(piece);
                onData(piece);
            },
            token);
        usage.addTo(*meter_);
        return response;
    }

private:
    const std::shared_ptr<HttpTransport> transport_;
    const std::shared_ptr<RequestMeter> meter_;
};

/// A provider that gives all calls to a different one.
class ProviderWrapper : public ModelProvider {
public:
    explicit ProviderWrapper(std::shared_ptr<ModelProvider> provider) : provider_(std::move(provider)) {}
    std::string id() const override { return provider_->id(); }
    std::string name() const override { return provider_->name(); }
    ConnectionStatus status() const override { return provider_->status(); }
    std::vector<ModelChoice> models() const override { return provider_->models(); }
    void refresh(CancelToken& token) override { provider_->refresh(token); }
    ModelAnswer send(const ModelRequest& request, CancelToken& token) override {
        return provider_->send(request, token);
    }

private:
    const std::shared_ptr<ModelProvider> provider_;
};

class MeteredProvider final : public ProviderWrapper {
public:
    MeteredProvider(std::shared_ptr<ModelProvider> provider, std::shared_ptr<RequestMeter> meter)
        : ProviderWrapper(std::move(provider)), meter_(std::move(meter)) {}
    ModelAnswer send(const ModelRequest& request, CancelToken& token) override {
        if (!meter_->take())
            return {{}, limitReached(*meter_), {}};
        return ProviderWrapper::send(request, token);
    }

private:
    const std::shared_ptr<RequestMeter> meter_;
};

// --- one generation ---

/// Keeps the requests and the answers on their way through. The controller tells only the last result.
class RecordingProvider final : public ProviderWrapper {
public:
    using ProviderWrapper::ProviderWrapper;

    struct Exchange {
        ModelRequest request;
        std::optional<ModelAnswer> answer; // empty while the request runs
    };
    std::vector<Exchange> exchanges() const {
        const std::lock_guard lock(mutex_);
        return exchanges_;
    }

    ModelAnswer send(const ModelRequest& request, CancelToken& token) override {
        std::size_t index = 0;
        {
            const std::lock_guard lock(mutex_);
            index = exchanges_.size();
            exchanges_.push_back({request, std::nullopt});
        }
        ModelAnswer answer = ProviderWrapper::send(request, token);
        const std::lock_guard lock(mutex_);
        exchanges_[index].answer = answer;
        return answer;
    }

private:
    mutable std::mutex mutex_;
    std::vector<Exchange> exchanges_;
};

std::string problemIn(const std::string& repairPrompt) {
    // The prompt of the user comes before the problem, and the last answer after it.
    const std::size_t start = repairPrompt.find(kProblemStart);
    if (start == std::string::npos)
        return "The reason is not known.";
    const std::size_t from = start + kProblemStart.size();
    const std::size_t end = repairPrompt.find(kProblemEnd, from);
    return repairPrompt.substr(from, end == std::string::npos ? end : end - from);
}

bool hasSilentKnob(std::string_view text) {
    return text.find(kSilentKnob) != std::string_view::npos ||
           text.find(kSilentKnobs) != std::string_view::npos;
}

/// Counts the silent knobs of each knob page in a repair request or in the message of a track. Each knob is
/// there with its place: `Filter 2 (Reso)`, or for the model `Filter 2 (kK14, "Reso")`. An error of the
/// check also has the second form, so only the text after the knob tells the difference. A label has 12
/// characters, thus 48 bytes at most.
std::array<int, kKnobPages.size()> silentKnobsIn(std::string_view text) {
    std::array<int, kKnobPages.size()> counts{};
    if (!hasSilentKnob(text))
        return counts;
    for (int knob = 0; knob < kKnobCount; ++knob) {
        const std::string place = displayPlace(static_cast<std::size_t>(knob), true) + " (";
        const std::string variable = "kK" + std::to_string(knob + 1) + ", \"";
        for (std::size_t at = text.find(place); at != std::string_view::npos; at = text.find(place, at + 1)) {
            const std::string_view rest = text.substr(at + place.size());
            const std::size_t end = rest.find("\") does not change the sound.");
            const bool isForModel = rest.starts_with(variable);
            if (isForModel && (end == std::string_view::npos || end > variable.size() + 48))
                continue;
            ++counts[static_cast<std::size_t>(knob / kKnobsPerPage)];
            break;
        }
    }
    return counts;
}

std::optional<WaitPhase> waitPhase(TrackPhase phase) {
    switch (phase) {
    case TrackPhase::reading:
        return WaitPhase::reading;
    case TrackPhase::writing:
        return WaitPhase::writing;
    case TrackPhase::checking:
        return WaitPhase::checking;
    case TrackPhase::repairing:
        return WaitPhase::repairing;
    case TrackPhase::loading:
        return WaitPhase::loading;
    default:
        return std::nullopt;
    }
}

/// A new session with one track that a model writes.
class Generation {
public:
    Generation(BackendRegistry& registry, std::shared_ptr<ModelProvider> provider, const PromptRow& row,
               const MeasureOptions& options, std::size_t index)
        : index_(index), provider_(std::make_shared<RecordingProvider>(std::move(provider))),
          controller_(registry, engine_), id_(controller_.session().tracks.front().id) {
        result_.row = row;
        controller_.setTempo(row.tempo);
        controller_.setScale(row.scale);
        controller_.setPrompt(id_, row.prompt);
        controller_.setProvider(provider_, options.model);
        if (options.audio)
            loadAudio(*options.audio, options.audioMode);
        start_ = lastUpdate_ = SteadyClock::now();
        controller_.generate(id_, options.sendsAudio);
    }

    std::size_t index() const { return index_; }

    /// Returns true when the generation is complete.
    bool update() {
        const auto phase = waitPhase(controller_.status(id_).phase);
        controller_.update();
        const auto now = SteadyClock::now();
        if (phase)
            result_.phases[static_cast<std::size_t>(*phase)] += seconds(now - lastUpdate_);
        lastUpdate_ = now;
        // The phase does not show this, because it is "repairing" while a part with a silent knob plays.
        if (!result_.secondsToFirst && controller_.session().find(id_)->current() != nullptr)
            result_.secondsToFirst = seconds(now - start_);
        return !controller_.hasPendingChange();
    }

    /// Call it one time, after update() returned true.
    MeasuredTrack takeResult() {
        result_.seconds = seconds(lastUpdate_ - start_);
        const TrackStatus status = controller_.status(id_);
        result_.plays = status.phase == TrackPhase::ready && !status.failed;
        result_.message = status.message;
        const TrackVersion* version = controller_.session().find(id_)->current();
        if (result_.plays) {
            result_.model = version->model;
            result_.part = writePart(version->part, version->prompt);
        }
        readChecks(result_.plays && version->origin == VersionOrigin::repaired);
        return std::move(result_);
    }

private:
    static double seconds(SteadyClock::duration time) { return std::chrono::duration<double>(time).count(); }

    /// In the app, a different thread reads and measures the file between these calls (F5).
    void loadAudio(const AudioResult& audio, AudioMode mode) {
        const std::uint64_t job = controller_.startAudio(id_, audio.source, true);
        controller_.setAudioMode(id_, mode);
        controller_.finishAudio(id_, job, audio);
    }

    /// The first request reads the prompt, the second one writes the part. A third one is the repair, so the
    /// first check failed or a knob does nothing. A provider can also hide a failure: it repeats a request
    /// if the answer had no usable format. The second answer is then the one repair (Q4).
    void readChecks(bool repairPlays) {
        const auto exchanges = provider_->exchanges();
        const auto hasAnswer = [&](std::size_t i) {
            return i < exchanges.size() && exchanges[i].answer && exchanges[i].answer->error.empty() &&
                   !exchanges[i].answer->text.empty();
        };
        const auto isRepeated = [&](std::size_t i) {
            return hasAnswer(i) && exchanges[i].answer->isRepeated;
        };
        for (std::size_t i = 0; i < exchanges.size(); ++i)
            result_.answers.push_back(hasAnswer(i) ? exchanges[i].answer->text : std::string());
        result_.usedAudio = hasAnswer(1) && exchanges[1].answer->usedAudio;
        // The message is about the part that plays at the end.
        const bool isGood = result_.plays && !hasSilentKnob(result_.message);
        if (exchanges.size() >= 3) {
            result_.first = Check::fail;
            result_.firstProblem = problemIn(exchanges[2].request.prompt);
            if (hasAnswer(2))
                result_.repair = repairPlays && isGood && !isRepeated(2) ? Check::pass : Check::fail;
        } else if (hasAnswer(1)) {
            result_.first = isGood ? Check::pass : Check::fail;
            if (!isGood) // for example, the part passed the check, but the instrument did not load
                result_.firstProblem = result_.message;
        }
        if (isRepeated(1)) {
            result_.repair = result_.first; // `fail` if the second answer also needed a repair
            result_.first = Check::fail;
            result_.firstProblem =
                kNotUsable + (result_.firstProblem.empty() ? "" : " " + result_.firstProblem);
        }
        result_.firstSilentKnobs = silentKnobsIn(result_.firstProblem);
        if (result_.plays)
            result_.lastSilentKnobs = silentKnobsIn(result_.message);
    }

    const std::size_t index_;
    const std::shared_ptr<RecordingProvider> provider_;
    Engine engine_;
    SessionController controller_;
    const std::uint64_t id_;
    MeasuredTrack result_;
    SteadyClock::time_point start_;
    SteadyClock::time_point lastUpdate_;
};

/// Decides if more prompts make sense. Without this, one problem of the account costs a request for each
/// prompt.
class StopRule {
public:
    /// Returns the reason to stop, or an empty text.
    std::string add(const MeasuredTrack& track, const ConnectionStatus& status) {
        if (track.first != Check::none) {
            failures_ = 0;
            return {};
        }
        ++failures_;
        const bool needsUser =
            status.state == ConnectionState::notConnected || status.state == ConnectionState::notSignedIn;
        if (needsUser)
            return status.message.empty() ? track.message : status.message;
        if (failures_ < kMaxFailuresInSequence)
            return {};
        return "The provider gave no part for " + std::to_string(failures_) +
               " prompts in sequence. The last message was: " + track.message;
    }

private:
    int failures_ = 0;
};

// --- the results ---

/// The smallest value that is not lower than this part of all values.
double valueAt(const std::vector<double>& sorted, double part) {
    const auto rank = static_cast<std::size_t>(std::ceil(part * static_cast<double>(sorted.size())));
    return sorted[std::max<std::size_t>(rank, 1) - 1];
}

MeasureSummary::Time summarizeTimes(std::vector<double> times) {
    if (times.empty())
        return {};
    std::sort(times.begin(), times.end());
    const std::size_t half = times.size() / 2;
    const double median = times.size() % 2 == 1 ? times[half] : (times[half - 1] + times[half]) / 2.0;
    return {median, valueAt(times, 0.9)};
}

template <typename... Values> std::string format(const char* pattern, Values... values) {
    std::array<char, 512> text{};
    std::snprintf(text.data(), text.size(), pattern, values...);
    return text.data();
}

std::string rate(int part, int count) {
    if (count == 0)
        return "-";
    return format("%d of %d (%.0f %%)", part, count, 100.0 * part / count);
}

std::vector<MeasuredTrack> tracksOf(const std::vector<MeasuredTrack>& tracks, const std::string& file) {
    std::vector<MeasuredTrack> result;
    std::copy_if(tracks.begin(), tracks.end(), std::back_inserter(result),
                 [&](const MeasuredTrack& track) { return track.row.file == file; });
    return result;
}

constexpr const char* kReportLine = "%-20.40s  %-9s %-17s %-18s %-17s %s\n";

std::string reportLine(const std::string& title, std::size_t wanted,
                       const std::vector<MeasuredTrack>& tracks) {
    const MeasureSummary summary = summarize(tracks);
    std::string count = std::to_string(summary.count);
    if (tracks.size() < wanted)
        count += " of " + std::to_string(wanted);
    return format(kReportLine, title.c_str(), count.c_str(), rate(summary.firstPasses, summary.count).c_str(),
                  rate(summary.passes, summary.count).c_str(),
                  format("%.1f s", summary.toFirst.median).c_str(),
                  format("%.1f s", summary.toEnd.median).c_str());
}

using SilentKnobs = std::array<int, kKnobPages.size()> MeasuredTrack::*;

/// F7: shows which knob page is difficult for the model.
std::string silentKnobTable(const std::vector<MeasuredTrack>& tracks) {
    constexpr const char* kLine = "%-20s  %-9s %-9s %-9s %s\n";
    const auto line = [&](const char* title, SilentKnobs knobs) {
        std::array<std::string, kKnobPages.size()> sums;
        for (std::size_t page = 0; page < sums.size(); ++page) {
            int sum = 0;
            for (const MeasuredTrack& track : tracks)
                sum += (track.*knobs)[page];
            sums[page] = std::to_string(sum);
        }
        return format(kLine, title, sums[0].c_str(), sums[1].c_str(), sums[2].c_str(), sums[3].c_str());
    };
    const auto pageName = [](std::size_t page) { return std::string(name(kKnobPages[page])); };
    return "\n" +
           format(kLine, "Silent knobs", pageName(0).c_str(), pageName(1).c_str(), pageName(2).c_str(),
                  pageName(3).c_str()) +
           line("First try", &MeasuredTrack::firstSilentKnobs) +
           line("At the end", &MeasuredTrack::lastSilentKnobs);
}

/// A provider can give the request to a different model, for example if the first one refuses it.
bool isFromOtherModel(const MeasuredTrack& track, const std::string& model) {
    return track.plays && !model.empty() && !track.model.starts_with(model);
}

int countOtherModels(const MeasuredRun& run) {
    return static_cast<int>(
        std::count_if(run.result.tracks.begin(), run.result.tracks.end(),
                      [&](const MeasuredTrack& track) { return isFromOtherModel(track, run.model); }));
}

/// The gate is about one model, so a good track of a different model does not help it.
bool meetsGateTargets(const MeasuredRun& run) {
    std::vector<MeasuredTrack> tracks = run.result.tracks;
    for (MeasuredTrack& track : tracks)
        if (isFromOtherModel(track, run.model))
            track.first = track.repair = Check::fail;
    return summarize(tracks).meetsTargets();
}

/// A tab or a line end would break the table.
std::string cell(std::string text) {
    std::replace_if(
        text.begin(), text.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
    return text.empty() ? "-" : text;
}

} // namespace

std::string_view name(MeasuredTrack::Check check) {
    switch (check) {
    case Check::none:
        return "-";
    case Check::pass:
        return "pass";
    case Check::fail:
        return "fail";
    }
    return "-";
}

std::vector<PromptRow> readPrompts(std::string_view text) {
    std::vector<PromptRow> rows;
    int number = 0;
    for (std::string line : split(text, '\n')) {
        ++number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || (number == 1 && line.starts_with("number\t")))
            continue;
        PromptRow row;
        std::string problem = readRow(line, row);
        if (problem.empty() && std::any_of(rows.begin(), rows.end(), [&](const PromptRow& other) {
                return other.number == row.number;
            }))
            problem = "The number " + row.number + " is there two times.";
        if (!problem.empty())
            throw std::runtime_error("Line " + std::to_string(number) + " of the prompts is not usable. " +
                                     problem);
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<PromptRow> readPromptFiles(const std::vector<fs::path>& files) {
    std::vector<PromptRow> all;
    for (const fs::path& path : files) {
        std::ifstream file(path, std::ios::binary);
        std::ostringstream text;
        text << file.rdbuf();
        if (!file)
            throw std::runtime_error("Cannot read " + path.string());
        for (PromptRow& row : readPrompts(text.str())) {
            row.file = path.filename().string();
            const auto same = std::find_if(
                all.begin(), all.end(), [&](const PromptRow& other) { return other.number == row.number; });
            if (same != all.end())
                throw std::runtime_error("The number " + row.number + " is in " + same->file + " and in " +
                                         row.file + ". Give each prompt its own number.");
            all.push_back(std::move(row));
        }
    }
    return all;
}

int RequestMeter::sent() const {
    const std::lock_guard lock(mutex_);
    return sent_;
}

bool RequestMeter::hasRoomFor(int requests) const {
    return sent() + requests <= limit_;
}

bool RequestMeter::take() {
    const std::lock_guard lock(mutex_);
    if (sent_ >= limit_) {
        hasRefused_ = true;
        return false;
    }
    ++sent_;
    return true;
}

bool RequestMeter::hasRefused() const {
    const std::lock_guard lock(mutex_);
    return hasRefused_;
}

void RequestMeter::addTokens(const std::string& model, const TokenUse& use) {
    const std::lock_guard lock(mutex_);
    TokenUse& sum = tokens_[model];
    sum.input += use.input;
    sum.cacheWrite += use.cacheWrite;
    sum.cacheRead += use.cacheRead;
    sum.output += use.output;
    sum.dollars += use.dollars;
}

std::map<std::string, TokenUse> RequestMeter::tokens() const {
    const std::lock_guard lock(mutex_);
    return tokens_;
}

std::shared_ptr<HttpTransport> meterTransport(std::shared_ptr<HttpTransport> transport,
                                              std::shared_ptr<RequestMeter> meter) {
    return std::make_shared<MeteredTransport>(std::move(transport), std::move(meter));
}

std::shared_ptr<ModelProvider> meterProvider(std::shared_ptr<ModelProvider> provider,
                                             std::shared_ptr<RequestMeter> meter) {
    return std::make_shared<MeteredProvider>(std::move(provider), std::move(meter));
}

/// One thread for all controllers, as in the app. Each controller has its own threads for the slow work.
MeasureResult measureProvider(BackendRegistry& registry, std::shared_ptr<ModelProvider> provider,
                              const std::vector<PromptRow>& rows, const MeasureOptions& options,
                              const std::function<void(const MeasuredTrack&)>& onTrack) {
    MeasureResult result;
    StopRule rule;
    std::vector<std::optional<MeasuredTrack>> tracks(rows.size());
    std::vector<std::unique_ptr<Generation>> active;
    std::size_t next = 0;
    // A prompt starts only if there is room for all its requests, so the limit does not cut a generation.
    const auto hasRoom = [&] {
        const int generations = static_cast<int>(active.size()) + 1;
        return !options.meter || options.meter->hasRoomFor(kMaxRequestsPerPrompt * generations);
    };
    for (;;) {
        while (result.stopReason.empty() && next < rows.size() &&
               active.size() < static_cast<std::size_t>(std::max(1, options.parallel)) && hasRoom()) {
            active.push_back(std::make_unique<Generation>(registry, provider, rows[next], options, next));
            ++next;
        }
        if (active.empty()) {
            if (result.stopReason.empty() && next < rows.size())
                result.stopReason = limitReached(*options.meter);
            break;
        }
        for (auto generation = active.begin(); generation != active.end();) {
            if (!(*generation)->update()) {
                ++generation;
                continue;
            }
            MeasuredTrack& track = tracks[(*generation)->index()].emplace((*generation)->takeResult());
            generation = active.erase(generation);
            const std::string reason = rule.add(track, provider->status());
            if (result.stopReason.empty() && next < rows.size())
                result.stopReason = reason;
            onTrack(track);
        }
        std::this_thread::sleep_for(kPollTime);
    }
    if (result.stopReason.empty() && options.meter && options.meter->hasRefused())
        result.stopReason = limitReached(*options.meter); // the limit cut the last generations
    for (auto& track : tracks)
        if (track)
            result.tracks.push_back(std::move(*track));
    return result;
}

MeasureSummary summarize(const std::vector<MeasuredTrack>& tracks) {
    MeasureSummary summary;
    std::vector<double> toFirst;
    std::vector<double> toEnd;
    for (const MeasuredTrack& track : tracks) {
        ++summary.count;
        summary.firstPasses += track.first == Check::pass ? 1 : 0;
        summary.passes += track.passes() ? 1 : 0;
        summary.withoutAnswer += track.first == Check::none ? 1 : 0;
        if (track.plays) {
            ++summary.playing;
            toFirst.push_back(track.secondsToFirst.value_or(track.seconds));
            toEnd.push_back(track.seconds);
        }
    }
    summary.toFirst = summarizeTimes(std::move(toFirst));
    summary.toEnd = summarizeTimes(std::move(toEnd));
    return summary;
}

std::string gateProblem(const MeasuredRun& run) {
    if (!run.result.isComplete())
        return "The run is not complete.";
    if (run.provider != kGateProvider || run.model != kGateModel)
        return "The gate needs Claude Opus 5.6 through the Claude API.";
    if (run.hasAudio)
        return "The gate has no audio clip.";
    if (run.rows.size() != static_cast<std::size_t>(kGatePrompts))
        return "The gate needs all " + std::to_string(kGatePrompts) +
               " prompts of quality/prompts.tsv and quality/prompts-gate.tsv.";
    return {};
}

bool passesGate(const MeasuredRun& run) {
    return gateProblem(run).empty() && meetsGateTargets(run);
}

std::string describe(const MeasuredRun& run) {
    const auto& tracks = run.result.tracks;
    std::string text =
        format(kReportLine, "", "Prompts", "First try", "After one repair", "First part plays", "End");
    std::vector<std::string> files;
    for (const PromptRow& row : run.rows)
        if (std::find(files.begin(), files.end(), row.file) == files.end())
            files.push_back(row.file);
    for (const std::string& file : files) {
        const auto wanted = std::count_if(run.rows.begin(), run.rows.end(),
                                          [&](const PromptRow& row) { return row.file == file; });
        text += reportLine(file, static_cast<std::size_t>(wanted), tracksOf(tracks, file));
    }
    text += reportLine("All", run.rows.size(), tracks);

    const MeasureSummary all = summarize(tracks);
    text +=
        format("\n%s of the tracks play. The times are medians of these tracks. 90 %% of them: first part "
               "in %.1f s, end in %.1f s.\n",
               rate(all.playing, all.count).c_str(), all.toFirst.slow, all.toEnd.slow);
    if (all.withoutAnswer > 0)
        text += format("Prompts for which the provider gave no part: %d. They count as failures.\n",
                       all.withoutAnswer);
    if (run.hasAudio) {
        const auto heard = std::count_if(tracks.begin(), tracks.end(),
                                         [](const MeasuredTrack& track) { return track.usedAudio; });
        text += format("Prompts for which the model got the clip as audio: %d of %d. The other ones used "
                       "only the measured values.\n",
                       static_cast<int>(heard), all.count);
    }
    if (const int others = countOtherModels(run); others > 0)
        text += format(
            "Tracks from a different model than the selected one: %d. The gate counts them as failures. "
            "See results.tsv.\n",
            others);
    text += silentKnobTable(tracks);
    if (!run.result.isComplete())
        text += "\nTHE RUN IS NOT COMPLETE: " + std::to_string(tracks.size()) + " of " +
                std::to_string(run.rows.size()) + " prompts. " + run.result.stopReason + "\n";

    text += format("\nGate, %d %% on the first try and %d %% after one repair, without the time: ",
                   kGateFirstTryPercent, kGateAfterRepairPercent);
    const std::string problem = gateProblem(run);
    if (!problem.empty())
        return text + "not passed. " + problem + "\n";
    return text + (meetsGateTargets(run) ? "passed.\n" : "not passed.\n");
}

std::string describe(const RequestMeter& meter) {
    std::string text = format("Requests: %d. The limit was %d.\n", meter.sent(), meter.limit());
    const auto tokens = meter.tokens();
    if (tokens.empty())
        return text + "The provider did not tell the number of tokens.\n";
    for (const auto& [model, use] : tokens) {
        text += format("Tokens of %.60s: input %lld, written to the cache %lld, read from the cache %lld, "
                       "output %lld",
                       model.empty() ? "the model" : model.c_str(), static_cast<long long>(use.input),
                       static_cast<long long>(use.cacheWrite), static_cast<long long>(use.cacheRead),
                       static_cast<long long>(use.output));
        text += use.dollars > 0.0 ? format(", %.2f dollars\n", use.dollars) : std::string("\n");
    }
    return text;
}

std::string resultsTable(const std::vector<MeasuredTrack>& tracks) {
    std::string text = "number\tfile\tgroup\tfirst\trepair\tplays\tfirst part plays\tend\treading\t"
                       "writing\tchecking\trepairing\tloading\tmodel\tused audio\tfirst problem\tmessage\n";
    for (const MeasuredTrack& track : tracks) {
        text += track.row.number + '\t' + cell(track.row.file) + '\t' + cell(track.row.group) + '\t' +
                std::string(name(track.first)) + '\t' + std::string(name(track.repair)) + '\t' +
                (track.plays ? "yes" : "no") + '\t' +
                (track.secondsToFirst ? format("%.2f", *track.secondsToFirst) : "-") +
                format("\t%.2f", track.seconds);
        for (const double seconds : track.phases)
            text += format("\t%.2f", seconds);
        text += '\t' + cell(track.model) + '\t' + (track.usedAudio ? "yes" : "no") + '\t' +
                cell(track.firstProblem) + '\t' + cell(track.message) + '\n';
    }
    return text;
}

void saveText(const fs::path& file, std::string_view text) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    if (!stream)
        throw std::runtime_error("Cannot write " + file.string());
}

void checkOutputFolder(const fs::path& folder) {
    std::error_code unreadable; // then the test file below gives the message
    if (fs::exists(folder / kResultsFile, unreadable))
        throw std::runtime_error("The folder " + folder.string() +
                                 " already has results. Give a new folder.");
    const fs::path test = folder / ".octet-write-test";
    saveText(test, "");
    fs::remove(test);
}

void saveTrack(const fs::path& folder, const MeasuredTrack& track) {
    if (!track.part.empty())
        saveText(folder / (track.row.number + ".json"), track.part + "\n");
    for (std::size_t i = 0; i < track.answers.size(); ++i)
        if (!track.answers[i].empty())
            saveText(folder / "raw" / (track.row.number + "-" + std::to_string(i) + ".json"),
                     track.answers[i] + "\n");
}

} // namespace octet
