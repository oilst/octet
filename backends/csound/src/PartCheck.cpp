#include "PartCheck.h"
#include "CsoundInstrument.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace octet::csound {
namespace {

constexpr int kBlockSize = 512;

constexpr int kExcerptBars = 2;
constexpr double kTailSeconds = 1.2;
constexpr double kMaxRenderSeconds = 20.0; // for very slow tempos
constexpr double kSilence = 0.0004;
constexpr double kMaxCpuLoad = 0.25; // for one part: a session has up to 16 tracks on one thread
// A short moment with much work stops the audio of the host, also if the average load is low. The start of a
// part can need more time, and one such block is not a problem that comes again. So the first block does not
// count, and the limit is for the third slowest block. A busy computer can also make some blocks slow, so a
// peak above the limit must occur in two measurements.
constexpr double kMaxPeakLoad = 1.0;
constexpr std::size_t kSlowBlocks = 3;
constexpr int kMaxThreads = 4;

// A knob is audible if the renders at its two ends differ by 10 percent in at least one window of 50 ms. This
// is a level change of about 1 dB, the smallest change that most listeners notice.
constexpr double kWindowSeconds = 0.05;
constexpr double kAudibleDifference = 0.1;
// Differences in windows that are 40 dB below the loudest window do not count.
constexpr double kQuietWindow = 0.01;

/// Processor time of this thread. Other programs and other threads do not change it.
double threadSeconds() {
#ifdef _WIN32
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#else
    timespec time{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
    return static_cast<double>(time.tv_sec) + 1.0e-9 * static_cast<double>(time.tv_nsec);
#endif
}

/// Two bars of a part as events, with positions from the start of the excerpt.
struct Excerpt {
    std::vector<NoteEvent> notes; // ascending by sampleOffset
    StepValues startValues;
    std::vector<StepValueEvent> values; // ascending by sampleOffset
    int numSamples = 0;
};

/// The part in time: which bars to render and with which notes. The part has its own length and repeats, as
/// in a session that does not cut it (T6), with its shifts and retrigs. The muted steps play, and also the
/// steps with a condition, because the user can switch them on at any time.
class Timeline {
public:
    /// A step value would hide a knob from the check (K7), so only the measurement of the load uses them.
    enum class Knobs { normal, withStepValues };

    Timeline(Part part, double tempo, double sampleRate, Knobs knobs)
        : sampleRate_(sampleRate), beatSeconds_(60.0 / std::clamp(tempo, 10.0, 999.0)) {
        part.mutedSteps.clear();
        for (StepSettings& settings : part.stepSettings) {
            settings.condition.reset();
            if (knobs == Knobs::normal)
                settings.values = {};
        }
        pattern_ = buildPattern(part, part.scale, kLegacyBars);
    }

    /// The bar with the first note.
    int firstBar() const {
        double first = pattern_.loopBeats;
        for (const Pattern::Event& event : pattern_.events)
            first = std::min(first, firstBeat(event));
        return pattern_.events.empty() ? 0 : barOf(first);
    }

    /// The start of the bars in which most notes sound at the same time, on average. The processor load is
    /// about proportional to this number.
    int densestBar() const {
        int last = 0;
        for (const Pattern::Event& event : pattern_.events)
            last = std::max(last, barOf(firstBeat(event)));
        int densest = firstBar();
        double most = soundIn(densest);
        for (int bar = densest + 1; bar <= last; ++bar)
            if (const double sound = soundIn(bar); sound > most) {
                most = sound;
                densest = bar;
            }
        return densest;
    }

    /// A note that sounds already at the start of the excerpt begins with the excerpt.
    Excerpt excerptFrom(int bar) const {
        const double seconds = kExcerptBeats * beatSeconds_ + kTailSeconds;
        Excerpt excerpt;
        excerpt.numSamples = static_cast<int>(std::min(seconds, kMaxRenderSeconds) * sampleRate_);
        const auto sampleAt = [&](double beat) {
            return static_cast<int>(std::lround(beat * beatSeconds_ * sampleRate_));
        };
        forEachIn(pattern_.events, bar, [&](const Pattern::Event& event, double start) {
            const double end = start + event.durationBeats;
            const double beat = std::max(0.0, start);
            if (beat < end)
                excerpt.notes.push_back(
                    {sampleAt(beat), event.pitch, event.velocity, (end - beat) * beatSeconds_});
        });
        std::ranges::stable_sort(excerpt.notes, {}, &NoteEvent::sampleOffset);
        excerpt.startValues = stepValuesAt(pattern_, bar * kBeatsPerBar);
        forEachIn(pattern_.changes, bar, [&](const Pattern::Change& change, double start) {
            if (start > 0.0) // no step has a condition here, so each change acts
                excerpt.values.push_back({sampleAt(start), change.values});
        });
        return excerpt;
    }

private:
    static constexpr double kExcerptBeats = kExcerptBars * kBeatsPerBar;

    static int barOf(double beat) { return static_cast<int>(std::floor(beat / kBeatsPerBar)); }

    /// The position in the song at which an event or a change acts for the first time. A shift can move it
    /// into the second pass of the track.
    template <typename Item> double firstBeat(const Item& item) const {
        return item.beat + (item.cycleOffset < 0 ? pattern_.loopBeats : 0.0);
    }

    /// Gives each event or change from the start of the song to the end of the excerpt. Its position counts
    /// from the start of the excerpt.
    template <typename Item, typename Use>
    void forEachIn(const std::vector<Item>& items, int bar, const Use& use) const {
        if (items.empty())
            return;
        const double excerptStart = bar * kBeatsPerBar;
        for (double pass = 0.0; pass < excerptStart + kExcerptBeats; pass += pattern_.loopBeats)
            for (const Item& item : items)
                if (const double beat = pass + item.beat;
                    beat >= firstBeat(item) && beat - excerptStart < kExcerptBeats)
                    use(item, beat - excerptStart);
    }

    /// The sum of the times in which the notes sound in the excerpt, with an allowance for releases.
    double soundIn(int bar) const {
        constexpr double kReleaseSeconds = 1.0;
        double sum = 0.0;
        forEachIn(pattern_.events, bar, [&](const Pattern::Event& event, double start) {
            const double end = start + event.durationBeats + kReleaseSeconds / beatSeconds_;
            sum += std::max(0.0, std::min(end, kExcerptBeats) - std::max(start, 0.0));
        });
        return sum;
    }

    Pattern pattern_; // one cycle; without notes, its length can be 0
    double sampleRate_;
    double beatSeconds_;
};

/// Plays an excerpt in blocks and measures the processor time. The function `next` gets each block before the
/// render: it sets the output buffers and returns false to stop. If the load is above the limit of the check,
/// the measurement stops after `stopSeconds` of processor time.
template <typename Next>
CpuLoad play(Instrument& instrument, const Excerpt& excerpt, RenderBlock block, double sampleRate,
             double stopSeconds, const Next& next) {
    std::vector<NoteEvent> events;
    std::vector<StepValueEvent> values;
    std::size_t note = 0;
    std::size_t change = 0;
    block.stepValues = excerpt.startValues;
    double load = 0.0;
    std::array<double, kSlowBlocks> slowest{}; // in seconds, the shortest one first
    const double begin = threadSeconds();
    double end = begin;
    for (int position = 0; position < excerpt.numSamples && !instrument.failed(); position += kBlockSize) {
        block.numSamples = std::min(kBlockSize, excerpt.numSamples - position);
        events.clear();
        for (; note < excerpt.notes.size() && excerpt.notes[note].sampleOffset < position + block.numSamples;
             ++note) {
            events.push_back(excerpt.notes[note]);
            events.back().sampleOffset -= position;
        }
        block.notes = events;
        values.clear();
        for (; change < excerpt.values.size() &&
               excerpt.values[change].sampleOffset < position + block.numSamples;
             ++change) {
            values.push_back(excerpt.values[change]);
            values.back().sampleOffset -= position;
        }
        block.stepValueEvents = values;
        if (!next(block, position))
            break;
        const double start = threadSeconds();
        instrument.render(block);
        end = threadSeconds();
        if (!values.empty())
            block.stepValues = values.back().values;
        // The last block can be shorter than the others.
        if (position > 0 && block.numSamples == kBlockSize && end - start > slowest.front()) {
            slowest.front() = end - start;
            std::ranges::sort(slowest);
        }
        load = (end - begin) * sampleRate / (position + block.numSamples);
        if (end - begin > stopSeconds && load > kMaxCpuLoad)
            break;
    }
    return {load, slowest.front() * sampleRate / kBlockSize};
}

std::array<double, kKnobCount> startKnobs(const Part& part) {
    std::array<double, kKnobCount> knobs{};
    for (std::size_t i = 0; i < kKnobCount; ++i)
        knobs[i] = part.knobs[i].value;
    return knobs;
}

struct Rendering {
    std::vector<float> left;
    std::vector<float> right;
    CpuLoad cpuLoad;
    std::string error;
    bool cancelled = false;
};

/// Renders excerpts of a part. Each render uses a new instrument.
class Renderer {
public:
    explicit Renderer(const CheckRequest& request) : request_(request) {}

    Rendering run(const Excerpt& excerpt, const std::array<double, kKnobCount>& knobs) const {
        Rendering result;
        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }
        auto [instrument, error] =
            CsoundInstrument::create(request_.part, request_.tempo, request_.sampleRate);
        if (instrument == nullptr) {
            result.error = error;
            return result;
        }
        instrument->keepErrorText();
        renderAll(*instrument, excerpt, knobs, result);
        if (!result.cancelled && !instrument->failed() && result.cpuLoad.peak > kMaxPeakLoad) {
            const double peak = result.cpuLoad.peak;
            instrument->reset();
            renderAll(*instrument, excerpt, knobs, result);
            result.cpuLoad.peak = std::min(result.cpuLoad.peak, peak);
        }
        if (!result.cancelled && instrument->failed())
            result.error = instrument->failureText();
        else if (result.cpuLoad.average > kMaxCpuLoad)
            result.error = "the instrument needs too much processor time (" +
                           std::to_string(std::lround(result.cpuLoad.average * 100.0)) +
                           "% of real time, the limit is " +
                           std::to_string(std::lround(kMaxCpuLoad * 100.0)) +
                           "%): use fewer oscillators, filters or grains, or shorter releases";
        else if (result.cpuLoad.peak > kMaxPeakLoad)
            result.error =
                "the instrument needs too much processor time in some short moments (" +
                std::to_string(std::lround(result.cpuLoad.peak * 100.0)) +
                "% of real time in several blocks of " + std::to_string(kBlockSize) +
                " samples): do the same work in each control period, and do less work at the start "
                "of a note";
        return result;
    }

private:
    bool isCancelled() const { return request_.cancelled != nullptr && request_.cancelled->load(); }

    void renderAll(CsoundInstrument& instrument, const Excerpt& excerpt,
                   const std::array<double, kKnobCount>& knobs, Rendering& result) const {
        constexpr double kStopSeconds = 0.4;
        result.left.resize(static_cast<std::size_t>(excerpt.numSamples));
        result.right.resize(static_cast<std::size_t>(excerpt.numSamples));
        RenderBlock block;
        block.knobs = knobs;
        block.tempo = request_.tempo;
        result.cpuLoad = play(instrument, excerpt, block, request_.sampleRate, kStopSeconds,
                              [&](RenderBlock& next, int position) {
                                  next.left = result.left.data() + position;
                                  next.right = result.right.data() + position;
                                  result.cancelled = isCancelled();
                                  return !result.cancelled;
                              });
    }

    const CheckRequest& request_;
};

/// Runs tasks on some threads. The destructor waits for them, also after an exception.
class TaskRunner {
public:
    template <typename Task> void run(int taskCount, const Task& task) {
        const auto work = [this, taskCount, &task] {
            for (int i = next_++; i < taskCount; i = next_++) {
                try {
                    task(i);
                } catch (...) {
                    const std::lock_guard lock(mutex_);
                    exception_ = std::current_exception();
                    next_ = taskCount;
                }
            }
        };
        {
            const Joiner joiner{threads_};
            const int cores = static_cast<int>(std::max(1U, std::thread::hardware_concurrency()));
            const int helpers = std::min({kMaxThreads, cores, taskCount}) - 1;
            try {
                threads_.reserve(kMaxThreads);
                for (int i = 0; i < helpers; ++i)
                    threads_.emplace_back(work);
            } catch (const std::system_error&) { // no more threads: this thread does the work
            }
            work();
        }
        if (exception_)
            std::rethrow_exception(exception_);
    }

private:
    struct Joiner {
        std::vector<std::thread>& threads;
        ~Joiner() {
            for (std::thread& thread : threads)
                thread.join();
        }
    };

    std::atomic<int> next_{0};
    std::mutex mutex_;
    std::exception_ptr exception_;
    std::vector<std::thread> threads_;
};

struct Level {
    double rms = 0.0;
    double peak = 0.0;
};

Level measure(const Rendering& rendering) {
    double sum = 0.0;
    double peak = 0.0;
    for (std::size_t i = 0; i < rendering.left.size(); ++i) {
        const double left = rendering.left[i];
        const double right = rendering.right[i];
        sum += left * left + right * right;
        peak = std::max({peak, std::abs(left), std::abs(right)});
    }
    const auto count = static_cast<double>(std::max<std::size_t>(1, rendering.left.size() * 2));
    return {std::sqrt(sum / count), peak};
}

struct WindowEnergy {
    double first = 0.0;
    double second = 0.0;
    double difference = 0.0;
};

/// The largest difference of two renders in one window: 0 for equal audio, 1 or more for different audio.
double largestDifference(const Rendering& a, const Rendering& b, double sampleRate) {
    const auto window = static_cast<std::size_t>(sampleRate * kWindowSeconds);
    std::vector<WindowEnergy> windows(a.left.size() / window + 1);
    double loudest = 0.0;
    for (std::size_t i = 0; i < a.left.size(); ++i) {
        WindowEnergy& energy = windows[i / window];
        for (const auto channel : {&Rendering::left, &Rendering::right}) {
            const double x = (a.*channel)[i];
            const double y = (b.*channel)[i];
            energy.first += x * x;
            energy.second += y * y;
            energy.difference += (x - y) * (x - y);
        }
        loudest = std::max({loudest, energy.first, energy.second});
    }
    double largest = 0.0;
    for (const WindowEnergy& energy : windows) {
        const double reference = std::max(energy.first, energy.second);
        if (reference > loudest * kQuietWindow * kQuietWindow)
            largest = std::max(largest, std::sqrt(energy.difference / reference));
    }
    return largest;
}

std::string knobName(const Part& part, std::size_t knob) {
    return "knob " + std::to_string(knob + 1) + " (kK" + std::to_string(knob + 1) + ", \"" +
           part.knobs[knob].label + "\")";
}

void checkKnobs(const CheckRequest& request, const Renderer& renderer, const Excerpt& excerpt,
                CheckResult& result) {
    std::array<Rendering, 2 * kKnobCount> renderings;
    const auto render = [&](int task) {
        const auto index = static_cast<std::size_t>(task);
        const Knob& knob = request.part.knobs[index / 2];
        auto knobs = startKnobs(request.part);
        knobs[index / 2] = index % 2 == 0 ? knob.min : knob.max;
        renderings[index] = renderer.run(excerpt, knobs);
    };
    TaskRunner().run(static_cast<int>(renderings.size()), render);

    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Rendering& low = renderings[2 * i];
        const Rendering& high = renderings[2 * i + 1];
        if (low.cancelled || high.cancelled) {
            result.error = "The check was cancelled.";
            return;
        }
        for (const Rendering* rendering : {&low, &high})
            if (!rendering->error.empty()) {
                result.error = "with " + knobName(request.part, i) + " at its " +
                               (rendering == &low ? "minimum: " : "maximum: ") + rendering->error;
                return;
            }
        result.knobAudible[i] = largestDifference(low, high, request.sampleRate) >= kAudibleDifference;
    }
}

} // namespace

CheckResult checkPart(const CheckRequest& request) {
    CheckResult result;
    if (request.part.notes.empty()) {
        result.error = "the part has no notes";
        return result;
    }
    if (!std::isfinite(request.tempo) || request.tempo <= 0.0) {
        result.error = "the tempo is not valid";
        return result;
    }
    const Timeline timeline(request.part, request.tempo, request.sampleRate, Timeline::Knobs::normal);
    const Renderer renderer(request);
    // Returns false if the check must stop.
    const auto accept = [&result](const Rendering& rendering) {
        result.cpuLoad = std::max(result.cpuLoad, rendering.cpuLoad.average);
        result.error = rendering.cancelled ? "The check was cancelled." : rendering.error;
        return result.error.empty();
    };
    const int firstBar = timeline.firstBar();
    const Excerpt firstBars = timeline.excerptFrom(firstBar);
    const Rendering base = renderer.run(firstBars, startKnobs(request.part));
    if (!accept(base))
        return result;
    const Level level = measure(base);
    result.rms = level.rms;
    result.peak = level.peak;
    if (level.rms <= kSilence) {
        result.error = "the instrument compiled but produced silence: check that aL and aR are assigned and "
                       "that the envelope and gain are not zero";
        return result;
    }
    const double gain = std::min(0.09 / level.rms, 0.85 / level.peak);
    if (gain > kMaxPartGain) {
        result.error = "the output is too quiet: increase the level in the code by a factor of about " +
                       std::to_string(std::lround(gain));
        return result;
    }
    result.gain = std::max(gain, kMinPartGain);
    // The level and the knobs use the first bars. A later bar can need more processor time.
    if (const int densest = timeline.densestBar(); densest != firstBar)
        if (!accept(renderer.run(timeline.excerptFrom(densest), startKnobs(request.part))))
            return result;
    checkKnobs(request, renderer, firstBars, result);
    result.ok = result.error.empty();
    return result;
}

CpuLoad measureCpuLoad(Instrument& instrument, const Part& part, double tempo, double sampleRate) {
    // A part with a load from 25 to 100 percent plays, so its slow blocks are also important.
    constexpr double kStopSeconds = 1.0;
    const Timeline timeline(part, tempo, sampleRate, Timeline::Knobs::withStepValues);
    std::array<float, kBlockSize> left{};
    std::array<float, kBlockSize> right{};
    RenderBlock block;
    block.knobs = startKnobs(part);
    block.tempo = tempo;
    block.left = left.data();
    block.right = right.data();
    const Excerpt excerpt = timeline.excerptFrom(timeline.densestBar());
    const auto measure = [&] {
        return play(instrument, excerpt, block, sampleRate, kStopSeconds,
                    [](const RenderBlock&, int) { return true; });
    };
    CpuLoad load = measure();
    if (load.peak > kMaxPeakLoad && !instrument.failed()) {
        instrument.reset();
        load.peak = std::min(load.peak, measure().peak);
    }
    return load;
}

} // namespace octet::csound
