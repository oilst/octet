// octet_generate: measures a real model provider with the code of the app (requirements Q4 and Q3), for
// example for the gate of phase 2. See quality/measure-provider.md.
#include "ClipFile.h"
#include "ProviderMeasurement.h"
#include "octet/agent/AgentProvider.h"
#include "octet/agent/CompanionAddress.h"
#include "octet/claude/ClaudeProvider.h"
#include "octet/csound/CsoundBackend.h"
#include "octet/macos/Keychain.h"
#include "octet/macos/UrlSessionTransport.h"
#include "octet/openrouter/OpenRouterProvider.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <termios.h>
#include <unistd.h>
#include <utility>

using namespace octet;
namespace fs = std::filesystem;

namespace {

constexpr int kFailure = 1;
constexpr int kWrongUse = 2;
constexpr int kMaxParallel = 4;
constexpr int kDefaultMaxRequests = 250;
/// A provider with an API can send each request again after a problem of the service. The meter enforces this
/// number, so the program can print it before the start.
constexpr int kMaxTriesWithApi = 3;

static_assert(kGateProvider == ClaudeProvider::kId);

constexpr const char* kHelp =
    R"(octet_generate --provider claude|openrouter|agent --prompts FILE --output FOLDER [options]
    Generates one track for each prompt with a real model, in the same way as the app. Prints the pass rates,
    the gate and the times, and writes the tracks, results.tsv and report.txt into the folder. Each prompt
    costs 2 or 3 requests.
    --provider claude      the Claude API with the key that GrooveLM saved in the keychain
    --provider openrouter  OpenRouter with the key that GrooveLM saved in the keychain
    --provider agent       the agent tool. GrooveLM Companion must run, or the GrooveLM app with Antigravity
    --prompts FILE         the format of quality/prompts.tsv: number, group, tempo, root, mode, prompt. You
                           can give this option more than one time
    --output FOLDER        a new folder, or a folder without results
    --model ID             default: the first model of the provider
    --only 1,5,9           only the prompts with these numbers
    --limit N              only the first N prompts
    --max-requests N       the program never sends more requests (default: 250). If it stops for this reason,
                           the run is not complete and does not pass the gate
    --parallel N           prompts at the same time, 1 to 4 (default: 1). The times are then longer
    --audio FILE           all prompts get the first 30 seconds of this WAV file with 44.1 kHz as their audio
                           clip. The model gets the measured values as text
    --audio-mode MODE      match (default) or imitate
    --send-audio           the model also gets the audio. This is an upload of the clip for each prompt
    --key-from-stdin       claude, openrouter: reads the key from the standard input and not from the keychain
    --without-modules      the reference text does not have the sound modules (spec F9)
    --socket PATH          agent: the socket of the server (default: the socket of the user)
There is no option for the key itself, because other users of the computer can see the arguments of a program.
)";

struct WrongUse : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Arguments {
    std::string provider;
    std::string socket;
    bool isKeyFromStdin = false;
    std::vector<fs::path> prompts;
    fs::path output;
    std::vector<int> only;
    int limit = 0; // 0: no limit
    int maxRequests = kDefaultMaxRequests;
    fs::path audio;
    bool hasAudioOptions = false; // an option that needs the clip
    MeasureOptions options;
    bool hasModules = true; // in the reference text
    bool wantsHelp = false;
};

int readNumber(std::string_view name, std::string_view text, int low, int high) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || value < low || value > high)
        throw WrongUse(std::string(name) + " needs whole numbers from " + std::to_string(low) + " to " +
                       std::to_string(high) + ".");
    return value;
}

std::vector<int> readNumbers(std::string_view name, const std::string& text) {
    std::vector<int> numbers;
    std::istringstream list(text);
    for (std::string item; std::getline(list, item, ',');)
        numbers.push_back(readNumber(name, item, 0, 999'999));
    if (numbers.empty())
        throw WrongUse(std::string(name) + " needs numbers with commas between them.");
    return numbers;
}

AudioMode readAudioMode(const std::string& text) {
    if (text == "match")
        return AudioMode::match;
    if (text == "imitate")
        return AudioMode::imitate;
    throw WrongUse("--audio-mode needs match or imitate.");
}

bool hasApi(const std::string& provider) {
    return provider == "claude" || provider == "openrouter";
}

/// Does not print an argument that it does not know, because it can be a key.
Arguments readArguments(int argc, char** argv) {
    Arguments result;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                throw WrongUse(std::string(argument) + " needs a value.");
            return argv[++i];
        };
        if (argument == "--provider") {
            result.provider = next();
        } else if (argument == "--model") {
            result.options.model = next();
        } else if (argument == "--prompts") {
            result.prompts.emplace_back(next());
        } else if (argument == "--output") {
            result.output = next();
        } else if (argument == "--only") {
            result.only = readNumbers(argument, next());
        } else if (argument == "--limit") {
            result.limit = readNumber(argument, next(), 1, 999'999);
        } else if (argument == "--max-requests") {
            result.maxRequests = readNumber(argument, next(), kMaxRequestsPerPrompt, 999'999);
        } else if (argument == "--parallel") {
            result.options.parallel = readNumber(argument, next(), 1, kMaxParallel);
        } else if (argument == "--audio") {
            result.audio = next();
        } else if (argument == "--audio-mode") {
            result.options.audioMode = readAudioMode(next());
            result.hasAudioOptions = true;
        } else if (argument == "--send-audio") {
            result.options.sendsAudio = true;
            result.hasAudioOptions = true;
        } else if (argument == "--key-from-stdin") {
            result.isKeyFromStdin = true;
        } else if (argument == "--without-modules") {
            result.hasModules = false;
        } else if (argument == "--socket") {
            result.socket = next();
        } else if (argument == "-h" || argument == "--help") {
            result.wantsHelp = true;
            return result;
        } else {
            throw WrongUse("Argument " + std::to_string(i) + " is not known.");
        }
    }
    if (!hasApi(result.provider) && result.provider != "agent")
        throw WrongUse("Give the provider: --provider claude, --provider openrouter or --provider agent.");
    if (result.prompts.empty() || result.output.empty())
        throw WrongUse("Give the prompts with --prompts and the folder for the results with --output.");
    if (result.isKeyFromStdin && !hasApi(result.provider))
        throw WrongUse("--key-from-stdin is only for --provider claude and --provider openrouter.");
    if (!result.socket.empty() && result.provider != "agent")
        throw WrongUse("--socket is only for --provider agent.");
    if (result.hasAudioOptions && result.audio.empty())
        throw WrongUse("--audio-mode and --send-audio are only for a run with --audio.");
    return result;
}

/// Keeps the key off the screen while the user types it.
class HiddenInput {
public:
    HiddenInput() : isTerminal_(::isatty(STDIN_FILENO) != 0 && ::tcgetattr(STDIN_FILENO, &before_) == 0) {
        if (!isTerminal_)
            return;
        std::cerr << "Type the key, then press Return: ";
        termios hidden = before_;
        hidden.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden);
    }
    HiddenInput(const HiddenInput&) = delete;
    HiddenInput& operator=(const HiddenInput&) = delete;
    ~HiddenInput() {
        if (!isTerminal_)
            return;
        ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &before_);
        std::cerr << "\n";
    }

private:
    termios before_{};
    bool isTerminal_;
};

std::string readKeyFromStdin() {
    const HiddenInput hidden;
    std::string key;
    std::getline(std::cin, key);
    const auto isSpace = [](unsigned char c) { return c <= ' '; };
    key.erase(key.begin(), std::find_if_not(key.begin(), key.end(), isSpace));
    key.erase(std::find_if_not(key.rbegin(), key.rend(), isSpace).base(), key.end());
    if (key.empty())
        throw std::runtime_error("There is no key in the standard input.");
    return key;
}

std::shared_ptr<ModelProvider> makeProvider(const Arguments& arguments, std::shared_ptr<RequestMeter> meter) {
    if (arguments.provider == "agent")
        return meterProvider(std::make_shared<AgentProvider>(
                                 arguments.socket.empty() ? defaultCompanionSocket() : arguments.socket),
                             std::move(meter));
    const bool isClaude = arguments.provider == "claude";
    std::function<ApiKey()> readKey = [isClaude] {
        return isClaude ? Keychain("claude-api", "GrooveLM: Claude API key").read()
                        : Keychain("openrouter", "GrooveLM: OpenRouter key").read();
    };
    if (arguments.isKeyFromStdin)
        readKey = [key = readKeyFromStdin()] { return ApiKey{key, {}}; };
    auto transport = meterTransport(std::make_shared<UrlSessionTransport>(), std::move(meter));
    if (isClaude)
        return std::make_shared<ClaudeProvider>(std::move(transport), std::move(readKey));
    return std::make_shared<OpenRouterProvider>(std::move(transport), std::move(readKey));
}

std::vector<PromptRow> selectPrompts(const Arguments& arguments) {
    std::vector<PromptRow> rows = readPromptFiles(arguments.prompts);
    for (const int number : arguments.only)
        if (std::none_of(rows.begin(), rows.end(),
                         [&](const PromptRow& row) { return std::stoi(row.number) == number; }))
            throw std::runtime_error("There is no prompt with the number " + std::to_string(number) + ".");
    if (!arguments.only.empty())
        std::erase_if(rows, [&](const PromptRow& row) {
            return std::count(arguments.only.begin(), arguments.only.end(), std::stoi(row.number)) == 0;
        });
    if (arguments.limit > 0 && rows.size() > static_cast<std::size_t>(arguments.limit))
        rows.resize(static_cast<std::size_t>(arguments.limit));
    if (rows.empty())
        throw std::runtime_error("There are no prompts.");
    return rows;
}

/// The highest number of requests that these prompts can need, or the limit of the user if it is lower.
int highestRequests(const Arguments& arguments, std::size_t prompts) {
    const std::size_t tries = hasApi(arguments.provider) ? kMaxTriesWithApi : 1;
    const std::size_t all = prompts * static_cast<std::size_t>(kMaxRequestsPerPrompt) * tries;
    return static_cast<int>(std::min(all, static_cast<std::size_t>(arguments.maxRequests)));
}

/// Finds the problems that the user must repair, before a request to a model costs money.
void connect(ModelProvider& provider) {
    CancelToken token;
    provider.refresh(token);
    const ConnectionStatus status = provider.status();
    if (status.state != ConnectionState::connected)
        throw std::runtime_error("There is no connection to " + provider.name() + ". " + status.message);
}

/// The default is the same as in the app. A model that does not exist would cost each prompt.
std::string selectModel(const ModelProvider& provider, const std::string& wanted) {
    const auto models = provider.models();
    if (wanted.empty())
        return models.empty() ? std::string() : models.front().id;
    std::string list;
    int others = 0; // OpenRouter has hundreds of models
    for (const ModelChoice& model : models) {
        if (model.id == wanted)
            return wanted;
        if (!model.isTested)
            ++others;
        else if (!model.id.empty())
            list += "\n    " + model.id + "  (" + model.name + ")";
    }
    if (others > 0)
        list += "\n    and " + std::to_string(others) + " models that nobody tested with GrooveLM";
    throw std::runtime_error("The provider does not have this model. Its models are:" + list);
}

/// Without this, the provider would use only the measured values, and each prompt would cost the same.
void checkAudioInput(const ModelProvider& provider, const std::string& model) {
    for (const ModelChoice& choice : provider.models())
        if (choice.id == model && choice.audio == AudioInput::none)
            throw std::runtime_error("This model does not accept audio. Select a different model, or remove "
                                     "--send-audio.");
}

std::string describeStart(const ModelProvider& provider, const MeasureOptions& options) {
    std::string text = "Provider: " + provider.name() + "\nModel:    " +
                       (options.model.empty() ? "the default of the provider" : options.model) + "\n";
    if (options.audio) {
        const double megabytes = static_cast<double>(options.audio->clip->wav.size()) / 1e6;
        std::array<char, 200> line{};
        std::snprintf(line.data(), line.size(), "Clip:     %.1f seconds, %.1f MB, mode \"%s\". %s\n",
                      options.audio->values.length, megabytes,
                      options.audioMode == AudioMode::match ? "Match" : "Imitate",
                      options.sendsAudio ? "The audio and the measured values go to the model."
                                         : "Only the measured values go to the model.");
        text += line.data();
    }
    return text;
}

void printStart(const ModelProvider& provider, const std::vector<PromptRow>& rows,
                const MeasureOptions& options) {
    const std::size_t count = rows.size();
    const auto limit = static_cast<std::size_t>(options.meter->limit());
    const std::size_t usual = kMaxRequestsPerPrompt * count; // without a repeated request
    std::cout << describeStart(provider, options) << "Prompts:  " << count << ", "
              << options.parallel << " at the same time"
              << "\nRequests: usually " << kMinRequestsPerPrompt * count << " to " << usual
              << ". The highest possible number is " << limit << ".\n";
    if (limit < usual)
        std::cout
            << "The limit is lower than the number of requests that these prompts can need. The run can "
               "stop before its end, and then it does not pass the gate.\n";
    if (options.parallel > 1)
        std::cout << "The times are longer than in the app, because the checks run at the same time.\n";
    std::cout << std::endl;
}

void printTrack(const MeasuredTrack& track) {
    std::printf("%s  first try: %-4s  repair: %-4s  ", track.row.number.c_str(), name(track.first).data(),
                name(track.repair).data());
    if (track.secondsToFirst)
        std::printf("plays after %.1f s", *track.secondsToFirst);
    else
        std::printf("does not play");
    std::printf(", end after %.1f s", track.seconds);
    if (track.usedAudio)
        std::printf(", used the audio");
    const std::string& reason = track.firstProblem.empty() ? track.message : track.firstProblem;
    std::printf("%s%s\n", reason.empty() ? "" : "  ", reason.c_str());
    std::fflush(stdout);
}

int run(const Arguments& arguments) {
    if (arguments.wantsHelp) {
        std::cout << kHelp;
        return 0;
    }
    const auto rows = selectPrompts(arguments);
    MeasureOptions options = arguments.options;
    if (!arguments.audio.empty())
        options.audio = std::make_shared<const AudioResult>(readClipFile(arguments.audio));
    checkOutputFolder(arguments.output);

    BackendRegistry registry;
    registry.add(makeCsoundBackend({.modules = arguments.hasModules}));
    if (const auto reason = registry.all().front()->unavailableReason(); !reason.empty())
        throw std::runtime_error("The Csound backend cannot start. " + reason);

    const auto meter = std::make_shared<RequestMeter>(highestRequests(arguments, rows.size()));
    options.meter = meter;
    const std::shared_ptr<ModelProvider> provider = makeProvider(arguments, meter);
    connect(*provider);
    options.model = selectModel(*provider, options.model);
    if (options.sendsAudio)
        checkAudioInput(*provider, options.model);
    const fs::path table = arguments.output / kResultsFile;
    saveText(table, resultsTable({}));
    printStart(*provider, rows, options);

    std::vector<MeasuredTrack> complete; // if the user stops the program, the table has all complete tracks
    MeasuredRun run{provider->id(), options.model, rows, {}, options.audio != nullptr};
    run.result = measureProvider(registry, provider, rows, options, [&](const MeasuredTrack& track) {
        printTrack(track);
        saveTrack(arguments.output, track);
        complete.push_back(track);
        saveText(table, resultsTable(complete));
    });
    saveText(table, resultsTable(run.result.tracks)); // in the sequence of the prompts
    const std::string report =
        describeStart(*provider, options) + "\n" + describe(run) + "\n" + describe(*meter);
    saveText(arguments.output / "report.txt", report);
    std::cout << "\n" << report << "Results: " << table.string() << "\n";
    return run.result.isComplete() ? 0 : kFailure;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(readArguments(argc, argv));
    } catch (const WrongUse& e) {
        std::cerr << e.what() << "\n\n" << kHelp;
        return kWrongUse;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return kFailure;
    }
}
