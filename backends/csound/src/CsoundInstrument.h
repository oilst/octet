// One loaded version of one track: one Csound instance with a voice and an effect (C2, S7).
#pragma once
#include "CodeGuard.h"
#include "Host.h"
#include "octet/core/Backend.h"
#include <array>
#include <atomic>
#include <cstdarg>
#include <memory>
#include <string>

namespace octet::csound {

/// Collects the messages of one Csound instance.
class MessageLog {
public:
    void add(const char* format, va_list arguments);
    void setKeepsText(bool keeps) { keepsText_ = keeps; }
    /// True after an error during the performance.
    bool hasRuntimeError() const { return hasRuntimeError_; }
    void clear();
    const std::string& text() const { return text_; }

private:
    bool keepsText_ = true; // false on the audio thread: text needs memory
    bool hasRuntimeError_ = false;
    std::string text_;
};

/// The complete Csound program for a part.
struct Orchestra {
    std::string text;
    int voiceLine = 0; // the line before the first line of the voice code
    int fxLine = 0;
    std::string error; // set if the guard rejects the code
};

Orchestra makeOrchestra(const Part& part);
/// The error lines of a Csound log as short text for the user and the model (C8).
std::string describeErrors(const std::string& log, const Orchestra& orchestra);

/// Csound calculates frames of 32 samples. The instrument collects the events of a frame and calculates the
/// frame when it is complete. Thus the output comes 32 samples later for each host block size, and a note
/// starts at its exact sample. The instrument reads the knobs and the tempo at the first sample of each
/// frame, and the step values at its last sample, so the output does not depend on the block size.
class CsoundInstrument final : public Instrument {
public:
    struct Created {
        std::unique_ptr<CsoundInstrument> instrument;
        std::string error;
    };
    /// The memory that playback can use: 64 MB up to 48 kHz. Delay lines and grains need memory in proportion
    /// to the sample rate, so the limit grows with it. With 64 voices the example "Grain cloud" needs two
    /// thirds of this limit at each sample rate. No other example or recipe needs more.
    static std::size_t memoryLimit(double sampleRate);
    static Created create(const Part& part, double tempo, double sampleRate) {
        return create(part, tempo, sampleRate, memoryLimit(sampleRate));
    }
    static Created create(const Part& part, double tempo, double sampleRate, std::size_t memoryLimit);

    ~CsoundInstrument() override;

    void render(const RenderBlock& block) noexcept override;
    void releaseNotes() noexcept override;
    /// This also ends the failed state, except after an error exit of Csound: then the instance is damaged
    /// and stays silent.
    void reset() noexcept override;
    int latencySamples() const noexcept override { return kFrameSize; }
    bool failed() const noexcept override { return failed_.load(std::memory_order_relaxed); }

    // Not for the audio thread.
    /// Keeps error text. Use it only for offline rendering.
    void keepErrorText() { log_.setKeepsText(true); }
    std::string failureText() const;
    std::size_t memoryUsed() const { return host_.arena.used(); }

private:
    static constexpr int kMaxVoices = 64;
    static constexpr int kMaxEventsPerFrame = 128;

    struct FrameEvent {
        double instrument = 0.0;
        int offset = 0; // samples from the start of the frame
        double pitch = 0.0;
        double velocity = 0.0;
        double duration = 0.0;
    };

    CsoundInstrument(const Part& part, double sampleRate, std::size_t memoryLimit);
    std::string start(double tempo);
    std::string compileOnLargeStack();
    std::string compile();
    std::string warmUp();
    int countWarmUpVoices(std::size_t bytesPerVoice) const;
    void resetSound();

    void readControls(const RenderBlock& block);
    void collectStepValues(const RenderBlock& block, int blockStart, int count);
    void updateTargets();
    void smoothKnobs();
    void collectNotes(const RenderBlock& block, int blockStart, int count);
    void addEvent(const FrameEvent& event);
    void addFade();
    void runFrame();
    bool performFrame();
    void sendEvent(const FrameEvent& event);
    void finishFrame();
    void fail();

    const Part part_;
    const double sampleRate_;
    Orchestra orchestra_;
    MessageLog log_;
    Host host_;
    CSOUND_* csound_ = nullptr;
    bool isAbandoned_ = false;

    std::array<FrameEvent, kMaxEventsPerFrame> events_{};
    int eventCount_ = 0;
    int framePosition_ = 0;
    bool snapKnobs_ = true;
    double smoothing_ = 0.0;     // the part of the distance that a knob moves in a frame
    double fastSmoothing_ = 0.0; // the same after a change of its step value
    int fastFrames_ = 0;         // the time of the fast speed
    std::array<double, kKnobCount> normalKnobs_{}; // without the step values, in the range of the knob
    StepValues stepValues_;                        // at the last sample that arrived
    StepValues usedStepValues_;                    // of the last frame
    std::array<int, kKnobCount> fastFramesLeft_{};
    const int releaseFadeFrames_;
    int fadeFramesLeft_ = 0;
    double fadeLeft_ = 0.0; // goes to 0 after a release, in the place of the notes that Csound stopped
    double fadeRight_ = 0.0;
    std::array<float, kFrameSize> readyLeft_{};
    std::array<float, kFrameSize> readyRight_{};
    bool hasInvalidOutput_ = false;
    std::atomic<bool> failed_{false};
};

} // namespace octet::csound
