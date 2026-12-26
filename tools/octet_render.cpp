// octet_render: renders sessions, checks parts and writes the example session, without the app.
#include "OfflineRenderer.h"
#include "octet/core/PartJson.h"
#include "octet/core/SessionCodec.h"
#include "octet/core/SessionController.h"
#include "octet/core/WavFile.h"
#include "octet/csound/CsoundBackend.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace octet;
namespace fs = std::filesystem;

namespace {

constexpr int kFailure = 1;
constexpr int kWrongUse = 2;

constexpr const char* kHelp = R"(octet_render [session.groovelm] -o out.wav [options]
    Renders a session to a 32-bit float WAV file. Without a session file, it renders the example session.
    --bars N      number of bars (default: the global length of the session)
    --rate N      sample rate (default: 48000)
    --block N     block size (default: 512)
    --stems       writes one more file for each track
octet_render --part part.json -o out.wav [options]
    Checks a part in the JSON answer format and renders it alone, in its own scale. The options are the same.
    --tempo N     beats per minute, 60 to 180 (default: 120)
octet_render --check part.json [--tempo N] [--knobs 16]
    Reads a part in the JSON answer format, checks it and prints the result. A part can have 4 or 16 knobs.
    --knobs 16    refuses a part with 4 knobs, as the app does for the answer of a model
octet_render --reference
    Prints the text that teaches a model to write a part for the sound engine.
octet_render --make-preset part.json -o name.groovelmpreset [--prompt TEXT] [--tempo N]
    Checks a part in the JSON answer format and writes it as a preset with the sound and the notes.
octet_render --write-example file.groovelm
    Writes the example session.
)";

struct WrongUse : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Arguments {
    enum class Mode { render, renderPart, check, reference, makePreset, writeExample, help };
    Mode mode = Mode::render;
    fs::path input;
    fs::path output;
    OfflineOptions options;
    std::string prompt; // of a preset
    int tempo = 120; // of a part; a session has its own tempo
    bool stems = false;
    bool isAnswer = false; // the part must have 16 knobs, as an answer of a model (F7)
};

int readNumber(std::string_view name, std::string_view text, int low, int high) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || value < low || value > high)
        throw WrongUse(std::string(name) + " needs a whole number from " + std::to_string(low) + " to " +
                       std::to_string(high) + ".");
    return value;
}

Arguments readArguments(int argc, char** argv) {
    Arguments result;
    bool hasTempo = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto next = [&]() -> std::string_view {
            if (i + 1 >= argc)
                throw WrongUse(std::string(argument) + " needs a value.");
            return argv[++i];
        };
        if (argument == "-o") {
            result.output = next();
        } else if (argument == "--bars") {
            result.options.bars = readNumber(argument, next(), 1, 10000);
        } else if (argument == "--rate") {
            result.options.sampleRate = readNumber(argument, next(), 22050, 384000);
        } else if (argument == "--block") {
            result.options.blockSizes = {readNumber(argument, next(), 1, 65536)};
        } else if (argument == "--stems") {
            result.stems = true;
        } else if (argument == "--tempo") {
            result.tempo =
                readNumber(argument, next(), static_cast<int>(kMinTempo), static_cast<int>(kMaxTempo));
            hasTempo = true;
        } else if (argument == "--knobs") {
            if (next() != std::to_string(kKnobCount))
                throw WrongUse("--knobs can only be 16.");
            result.isAnswer = true;
        } else if (argument == "--reference") {
            result.mode = Arguments::Mode::reference;
        } else if (argument == "--part") {
            result.mode = Arguments::Mode::renderPart;
            result.input = next();
        } else if (argument == "--check") {
            result.mode = Arguments::Mode::check;
            result.input = next();
        } else if (argument == "--make-preset") {
            result.mode = Arguments::Mode::makePreset;
            result.input = next();
        } else if (argument == "--prompt") {
            result.prompt = next();
        } else if (argument == "--write-example") {
            result.mode = Arguments::Mode::writeExample;
            result.output = next();
        } else if (argument == "-h" || argument == "--help") {
            result.mode = Arguments::Mode::help;
            return result;
        } else if (argument.starts_with("-")) {
            throw WrongUse("Unknown option: " + std::string(argument));
        } else if (result.input.empty()) {
            result.input = argument;
        } else {
            throw WrongUse("Give only one session file.");
        }
    }
    const bool isPart = result.mode == Arguments::Mode::renderPart ||
                        result.mode == Arguments::Mode::check || result.mode == Arguments::Mode::makePreset;
    if (hasTempo && !isPart)
        throw WrongUse("--tempo is only for --part, --check and --make-preset. A session has its own tempo.");
    if (!result.prompt.empty() && result.mode != Arguments::Mode::makePreset)
        throw WrongUse("--prompt is only for --make-preset.");
    if (result.isAnswer && result.mode != Arguments::Mode::check)
        throw WrongUse("--knobs is only for --check.");
    if ((result.mode == Arguments::Mode::render || result.mode == Arguments::Mode::renderPart ||
         result.mode == Arguments::Mode::makePreset) &&
        result.output.empty())
        throw WrongUse("Give an output file with -o.");
    return result;
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    if (!file)
        throw std::runtime_error("Cannot read " + path.string());
    return text.str();
}

Session exampleSession(BackendRegistry& registry) {
    Engine engine;
    SessionController controller(registry, engine);
    controller.loadExampleSession();
    return controller.session();
}

Session openSession(BackendRegistry& registry, const fs::path& path) {
    if (path.empty())
        return exampleSession(registry);
    auto loaded = loadSession(readFile(path));
    if (!loaded.session)
        throw std::runtime_error("Cannot open " + path.string() + ". " + loaded.error);
    return std::move(*loaded.session);
}

Part readPart(const fs::path& path, bool isAnswer = false) {
    PartImportOptions options;
    options.acceptsSteps = !isAnswer; // an answer of a model has other rules, see PartImportOptions
    PartImportResult parsed = parsePart(readFile(path), options);
    if (!parsed.part)
        throw std::runtime_error("The part is not usable. " + parsed.error);
    return std::move(*parsed.part);
}

/// A session with only this part, imported in the same way as in the app. It has the scale and the bars of
/// the part, so the notes do not change.
Session partSession(BackendRegistry& registry, const fs::path& path, int tempo) {
    const Part part = readPart(path);
    Engine engine;
    SessionController controller(registry, engine);
    Session session = controller.session();
    session.tempo = tempo;
    session.scale = part.scale;
    session.bars = part.bars; // also 8, which setBars() refuses
    controller.replaceSession(std::move(session));
    const std::uint64_t track = controller.session().tracks.front().id;
    controller.importPart(track, readFile(path));
    controller.waitUntilIdle();
    if (const TrackStatus status = controller.status(track); status.failed)
        throw std::runtime_error(status.message);
    return controller.session();
}

struct Level {
    double peak = 0.0;
    double sumOfSquares = 0.0;
    std::int64_t samples = 0;

    void add(const StereoBuffer& audio, int numSamples) {
        for (const float* channel : {audio.left, audio.right})
            for (int i = 0; i < numSamples; ++i) {
                const double value = channel[i];
                peak = std::max(peak, std::abs(value));
                sumOfSquares += value * value;
            }
        samples += 2 * static_cast<std::int64_t>(numSamples);
    }
    double rms() const { return samples > 0 ? std::sqrt(sumOfSquares / static_cast<double>(samples)) : 0.0; }
};

std::string inDecibels(double level) {
    if (level < 1e-6)
        return "silent";
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%.1f dB", 20.0 * std::log10(level));
    return text.data();
}

void printLevel(const std::string& name, const Level& level) {
    std::printf("%-24s peak %.4f (%s), rms %.4f (%s)\n", name.c_str(), level.peak,
                inDecibels(level.peak).c_str(), level.rms(), inDecibels(level.rms()).c_str());
}

/// For example "Track 2, Disco bass". The number is the number of the host output.
std::string trackName(const Track& track) {
    const TrackVersion* version = track.current();
    return "Track " + std::to_string(track.slot + 1) +
           (version != nullptr ? ", " + version->part.title : std::string(", empty"));
}

/// loop.wav becomes loop-track2.wav.
fs::path stemPath(const fs::path& output, int slot) {
    fs::path result = output;
    result.replace_filename(output.stem().string() + "-track" + std::to_string(slot + 1) +
                            output.extension().string());
    return result;
}

int render(BackendRegistry& registry, const Session& session, const Arguments& arguments) {
    const int bars = arguments.options.bars > 0 ? arguments.options.bars : session.bars;
    if (bars * kBeatsPerBar * 60.0 / session.tempo * arguments.options.sampleRate >
        static_cast<double>(WavFile::maxFrames(WavFile::SampleFormat::float32)))
        throw std::runtime_error("The result is too long for a WAV file. Use fewer bars.");

    const int rate = static_cast<int>(arguments.options.sampleRate);
    WavFile mainFile(arguments.output, rate);
    std::map<int, WavFile> stems; // by slot
    std::map<int, Level> levels;
    for (const Track& track : session.tracks) {
        levels[track.slot];
        if (arguments.stems)
            stems.emplace(track.slot, WavFile(stemPath(arguments.output, track.slot), rate));
    }

    Level mainLevel;
    const auto result =
        renderOffline(registry, session, arguments.options, [&](const OutputBuffers& audio, int numSamples) {
            mainFile.write(audio.main.left, audio.main.right, numSamples);
            mainLevel.add(audio.main, numSamples);
            for (auto& [slot, level] : levels)
                level.add(audio.slots[static_cast<std::size_t>(slot)], numSamples);
            for (auto& [slot, file] : stems) {
                const auto& stem = audio.slots[static_cast<std::size_t>(slot)];
                file.write(stem.left, stem.right, numSamples);
            }
        });
    bool written = mainFile.finish();
    for (auto& [slot, file] : stems)
        written = file.finish() && written;
    if (!written)
        throw std::runtime_error("Cannot write " + arguments.output.string());

    printLevel("Main", mainLevel);
    for (const Track& track : result.session.tracks)
        printLevel(trackName(track), levels[track.slot]);
    std::printf("%d bars, %.2f s of audio at %d Hz, rendered in %.3f s (%.0f times real time)\n", bars,
                result.audioSeconds, rate, result.engineSeconds,
                result.audioSeconds / std::max(result.engineSeconds, 1e-9));
    for (const auto& problem : result.problems)
        std::cerr << trackName(*result.session.find(problem.trackId)) << " has no sound. " << problem.message
                  << "\n";
    return result.problems.empty() ? 0 : kFailure;
}

int check(Backend& backend, const fs::path& path, int tempo, bool isAnswer) {
    const Part part = readPart(path, isAnswer);
    std::printf("%s: %s, %s, %d notes, %s\n", part.title.c_str(), part.pitched ? "pitched" : "drums",
                displayLength(part.steps).c_str(), countNotes(part), displayName(part.scale).c_str());

    const CheckResult result = backend.check({part, static_cast<double>(tempo), 48000.0, nullptr});
    if (!result.ok) {
        std::cerr << "The check failed. " << result.error << "\n";
        return kFailure;
    }
    // The app plays such a part and asks the model for a repair. Here it is a failure, so that the results of
    // quality/measure.sh stay comparable.
    const auto nameOf = [&](std::size_t knob) {
        return "knob " + std::to_string(knob + 1) +
               (part.knobs.hasPages() ? ", " + displayPlace(knob, true) : std::string());
    };
    std::string silentKnobs;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if (result.knobEffects[i] == KnobEffect::silent)
            silentKnobs += (silentKnobs.empty() ? "" : "; ") + nameOf(i) + ", " + part.knobs[i].label;
    if (!silentKnobs.empty()) {
        std::cerr << "The check failed. No audible difference between the minimum and the maximum of "
                  << silentKnobs << ". Use each knob in the code so that it clearly changes the sound.\n";
        return kFailure;
    }
    std::printf("The check passed.\npeak %.4f, rms %.4f, gain %.3f, processor load %.1f %%\n", result.peak,
                result.rms, result.gain, 100.0 * result.cpuLoad);
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        std::printf("%s, %s: %s\n", nameOf(i).c_str(), part.knobs[i].label.c_str(),
                    result.knobEffects[i] == KnobEffect::audible ? "changes the sound"
                                                                 : "has no effect, because of a locked knob");
    return 0;
}

int writeText(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text << "\n";
    file.close();
    if (!file)
        throw std::runtime_error("Cannot write " + path.string());
    return 0;
}

int makePresetFile(Backend& backend, const Arguments& arguments) {
    if (const int result = check(backend, arguments.input, arguments.tempo, false); result != 0)
        return result;
    TrackVersion version;
    version.part = readPart(arguments.input);
    version.prompt = arguments.prompt;
    version.backendId = backend.info().id;
    return writeText(arguments.output, writePreset(makePreset(version, PresetContent::patchAndComposition)));
}

int run(const Arguments& arguments) {
    if (arguments.mode == Arguments::Mode::help) {
        std::cout << kHelp;
        return 0;
    }
    BackendRegistry registry;
    registry.add(makeCsoundBackend());
    Backend& backend = *registry.all().front();
    if (const auto reason = backend.unavailableReason(); !reason.empty())
        throw std::runtime_error("The Csound backend cannot start. " + reason);
    switch (arguments.mode) {
    case Arguments::Mode::check:
        return check(backend, arguments.input, arguments.tempo, arguments.isAnswer);
    case Arguments::Mode::reference:
        std::cout << backend.referenceText();
        return 0;
    case Arguments::Mode::renderPart:
        return render(registry, partSession(registry, arguments.input, arguments.tempo), arguments);
    case Arguments::Mode::makePreset:
        return makePresetFile(backend, arguments);
    case Arguments::Mode::writeExample:
        return writeText(arguments.output, saveSession(exampleSession(registry)));
    default:
        return render(registry, openSession(registry, arguments.input), arguments);
    }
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
