#include "octet/csound/CsoundBackend.h"
#include "CsoundInstrument.h"
#include "Examples.h"
#include "PartCheck.h"
#include "ReferenceText.h"
#include "Tokenizer.h"
#include "csound.h"
#include <exception>
#include <utility>

namespace octet {
namespace {

std::string versionText() {
    const int version = csoundGetVersion(); // 7000 for 7.00.0
    return std::to_string(version / 1000) + "." + std::to_string(version / 10 % 100) + "." +
           std::to_string(version % 10);
}

class CsoundBackend final : public Backend {
public:
    BackendInfo info() const override {
        return {"csound",
                "Csound",
                versionText(),
                {.pitched = true, .drums = true, .samples = false, .granular = true, .effectTails = true}};
    }

    /// Csound is a part of the application, so it is always there.
    std::string unavailableReason() const override { return {}; }

    std::string referenceText() const override { return csound::makeReferenceText(); }

    std::vector<TrackVersion> examples() const override { return csound::exampleTracks(); }

    TrackCode withoutComments(const TrackCode& code) const override {
        TrackCode result = code;
        for (CodeSection& section : result)
            section.text = csound::removeComments(section.text);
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
};

} // namespace

std::unique_ptr<Backend> makeCsoundBackend() {
    return std::make_unique<CsoundBackend>();
}

} // namespace octet
