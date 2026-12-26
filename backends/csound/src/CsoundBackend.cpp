#include "octet/csound/CsoundBackend.h"
#include "CodeGuard.h"
#include "CsoundInstrument.h"
#include "Examples.h"
#include "ModuleOrigins.h"
#include "Modules.h"
#include "PartCheck.h"
#include "ReferenceText.h"
#include "Tokenizer.h"
#include "csound.h"
#include <algorithm>
#include <array>
#include <exception>
#include <iterator>
#include <string_view>
#include <utility>

namespace octet {
namespace {

std::string versionText() {
    const int version = csoundGetVersion(); // 7000 for 7.00.0
    return std::to_string(version / 1000) + "." + std::to_string(version / 10 % 100) + "." +
           std::to_string(version % 10);
}

/// The notes of each chord number, in semitones above the note that the track plays.
constexpr std::array<std::string_view, csound::kChordCount> kChords = {
    "an octave: 0 and 12",           "a fifth chord: 0, 7 and 12",         "a sus4 chord: 0, 5, 7 and 12",
    "a minor chord: 0, 3, 7 and 12", "a minor 7 chord: 0, 3, 7 and 10",    "a minor 9 chord: 0, 3, 10 and 14",
    "a minor 11 chord: 0, 3, 10 and 17", "a 6/9 chord: 0, 2, 9 and 16",    "a major 9 chord: 0, 4, 11 and 14",
    "a major 7 chord: 0, 4, 7 and 11",   "a major chord: 0, 4, 7 and 12"};

class CsoundBackend final : public Backend {
public:
    explicit CsoundBackend(const CsoundOptions& options) : options_(options) {}

    BackendInfo info() const override {
        return {"csound",
                "Csound",
                versionText(),
                {.pitched = true, .drums = true, .samples = false, .granular = true, .effectTails = true}};
    }

    /// Csound is a part of the application, so it is always there.
    std::string unavailableReason() const override { return {}; }

    std::string referenceText() const override { return csound::makeReferenceText(options_.modules); }

    std::vector<TrackVersion> examples() const override { return csound::exampleTracks(); }

    TrackCode withoutComments(const TrackCode& code) const override {
        TrackCode result = code;
        for (CodeSection& section : result)
            section.text = csound::removeComments(section.text);
        return result;
    }

    std::string harmonyNote(const TrackCode& code) const override {
        try {
            csound::TableList tables;
            const std::string voice = codeSection(code, "voice");
            const auto chords = csound::guardCode(voice, csound::CodeRole::voice, tables).chords;
            if (chords.empty())
                return {};
            if (std::ranges::count(chords, chords.front()) != std::ssize(chords) || !chords.front())
                return "Each note is the root of a chord.";
            return "Each note is the root of " +
                   std::string(kChords.at(static_cast<std::size_t>(*chords.front()))) +
                   " semitones.";
        } catch (...) {
            return {};
        }
    }

    std::vector<SoundModule> modules(const TrackCode& code) const override {
        std::vector<SoundModule> result;
        try {
            for (const CodeSection& section : code)
                csound::findModules(section.text, result);
        } catch (...) { // the code has an error, so it does not play
        }
        return result;
    }

    CheckResult check(const CheckRequest& request) override {
        CheckResult result;
        try {
            return csound::checkPart(request);
        } catch (const std::exception& exception) {
            result.error = std::string("The check stopped: ") + exception.what();
        } catch (...) {
            result.error = "The check stopped with an unknown error.";
        }
        return result;
    }

    LoadResult load(const Part& part, double tempo, const PlaybackSettings& settings) override {
        try {
            auto [instrument, error] = csound::CsoundInstrument::create(part, tempo, settings.sampleRate);
            LoadResult result;
            result.error = std::move(error);
            if (instrument != nullptr && settings.measureLoad) {
                const auto load = csound::measureCpuLoad(*instrument, part, tempo, settings.sampleRate);
                result.cpuLoad = load.average;
                result.peakLoad = load.peak;
                instrument->reset();
                if (instrument->failed()) { // an error that the reset cannot repair
                    result.error = instrument->failureText();
                    return result;
                }
            }
            result.instrument = std::move(instrument);
            return result;
        } catch (const std::exception& exception) {
            return {nullptr, std::string("The part did not load: ") + exception.what()};
        } catch (...) {
            return {nullptr, "The part did not load because of an unknown error."};
        }
    }

private:
    CsoundOptions options_;
};

} // namespace

std::unique_ptr<Backend> makeCsoundBackend(const CsoundOptions& options) {
    return std::make_unique<CsoundBackend>(options);
}

} // namespace octet
