#include "PartCheck.h"
#include "CsoundInstrument.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <compare>
#include <ctime>
#include <exception>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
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

// A knob is audible if two renders with different values of it differ by 10 percent in at least one window of
// 50 ms. This is a level change of about 1 dB, the smallest change that most listeners notice.
constexpr double kWindowSeconds = 0.05;
constexpr double kAudibleDifference = 0.1;
// Differences in windows that are 40 dB below the loudest window do not count.
constexpr double kQuietWindow = 0.01;

using KnobValues = std::array<double, kKnobCount>;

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

KnobValues startKnobs(const Part& part) {
    KnobValues knobs{};
    for (std::size_t i = 0; i < kKnobCount; ++i)
        knobs[i] = part.knobs[i].value;
    return knobs;
}

struct Rendering {
    std::vector<float> left;
    std::vector<float> right;
    CpuLoad cpuLoad;
    std::string error;
    bool isStopped = false;   // by the user or by the time limit
    bool isDifferent = false; // from the reference, in an audible way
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

/// Compares a render with a reference, window by window, while the render grows. The reference stays in
/// memory during the comparison.
class Comparison {
public:
    struct Reference {
        Reference(Rendering rendering, double sampleRate)
            : audio(std::move(rendering)), window(static_cast<std::size_t>(sampleRate * kWindowSeconds)) {
            for (std::size_t start = 0; start < audio.left.size(); start += window) {
                double energy = 0.0;
                for (std::size_t i = start; i < std::min(start + window, audio.left.size()); ++i)
                    energy += energyOf(audio.left[i], audio.right[i]);
                energies.push_back(energy);
                loudest = std::max(loudest, energy);
            }
        }
        Rendering audio;
        std::size_t window;
        std::vector<double> energies; // of the windows; the last one can be shorter
        double loudest = 0.0;
    };

    explicit Comparison(const Reference& reference) : reference_(reference), loudest_(reference.loudest) {}

    /// Compares the next windows that are complete in the first `numSamples` samples. At the end of the
    /// reference, this is also the last window. Returns true at an audible difference.
    bool isAudibleIn(const Rendering& rendering, std::size_t numSamples) {
        const std::size_t length = reference_.audio.left.size();
        for (; next_ < reference_.energies.size(); ++next_) {
            const std::size_t start = next_ * reference_.window;
            const std::size_t end = std::min(start + reference_.window, length);
            if (end > numSamples)
                return false;
            double energy = 0.0;
            double difference = 0.0;
            for (std::size_t i = start; i < end; ++i) {
                energy += energyOf(rendering.left[i], rendering.right[i]);
                difference += energyOf(static_cast<double>(rendering.left[i]) - reference_.audio.left[i],
                                       static_cast<double>(rendering.right[i]) - reference_.audio.right[i]);
            }
            loudest_ = std::max(loudest_, energy);
            const double level = std::max(energy, reference_.energies[next_]);
            if (level > loudest_ * kQuietWindow * kQuietWindow &&
                std::sqrt(difference / level) >= kAudibleDifference)
                return true;
        }
        return false;
    }

private:
    static double energyOf(double left, double right) { return left * left + right * right; }

    const Reference& reference_;
    double loudest_;
    std::size_t next_ = 0;
};

/// Renders excerpts of a part, also on some threads at the same time. An instrument is used again after a
/// reset, because it takes a long time to compile the code.
class Renderer {
public:
    Renderer(const CheckRequest& request, double maxSeconds)
        : request_(request), maxSeconds_(maxSeconds), start_(std::chrono::steady_clock::now()) {}

    /// What to do with the reference of a render. A short render finds only a difference. A complete one also
    /// finds the errors that come later, and the load.
    enum class Length { complete, untilDifferent };

    Rendering run(const Excerpt& excerpt, const KnobValues& knobs,
                  const Comparison::Reference* reference = nullptr, Length length = Length::complete) {
        Rendering result;
        result.isStopped = mustStop();
        if (result.isStopped)
            return result;
        if (std::unique_ptr<CsoundInstrument> used = takeInstrument()) {
            render(*used, excerpt, knobs, reference, length, result);
            if (result.error.empty()) {
                keep(std::move(used));
                return result;
            }
            // The renders before can use memory of the instrument. Only a new instrument tells for sure if
            // the knob values are the reason, so the result does not depend on the order of the renders (H3).
            result = {};
        }
        auto [instrument, error] =
            CsoundInstrument::create(request_.part, request_.tempo, request_.sampleRate);
        if (instrument == nullptr) {
            result.error = error;
            return result;
        }
        instrument->keepErrorText();
        render(*instrument, excerpt, knobs, reference, length, result);
        if (result.error.empty())
            keep(std::move(instrument));
        return result;
    }

    /// Why the renders stopped before their end.
    std::string stopReason() const {
        if (isCancelled())
            return "The check was cancelled.";
        return "the check did not end in " + std::to_string(std::lround(maxSeconds_)) +
               " seconds: use fewer notes or simpler code";
    }

private:
    bool isCancelled() const { return request_.cancelled != nullptr && request_.cancelled->load(); }
    bool mustStop() const {
        const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start_;
        return isCancelled() || time.count() > maxSeconds_;
    }

    std::unique_ptr<CsoundInstrument> takeInstrument() {
        const std::lock_guard lock(mutex_);
        if (instruments_.empty())
            return nullptr;
        auto instrument = std::move(instruments_.back());
        instruments_.pop_back();
        return instrument;
    }

    /// Only for an instrument without an error. A reset cannot repair an instance after an error exit.
    void keep(std::unique_ptr<CsoundInstrument> instrument) {
        instrument->reset();
        if (instrument->failed())
            return;
        const std::lock_guard lock(mutex_);
        instruments_.push_back(std::move(instrument));
    }

    void render(CsoundInstrument& instrument, const Excerpt& excerpt, const KnobValues& knobs,
                const Comparison::Reference* reference, Length length, Rendering& result) const {
        renderAll(instrument, excerpt, knobs, reference, length, result);
        const auto isComplete = [&] { return !result.isStopped && !endsEarly(result, length); };
        if (isComplete() && !instrument.failed() && result.cpuLoad.peak > kMaxPeakLoad) {
            const double peak = result.cpuLoad.peak;
            instrument.reset();
            renderAll(instrument, excerpt, knobs, reference, length, result);
            result.cpuLoad.peak = std::min(result.cpuLoad.peak, peak);
        }
        if (!result.isStopped && instrument.failed())
            result.error = instrument.failureText();
        else if (isComplete()) // a part of the excerpt does not show the load
            result.error = describeLoad(result.cpuLoad);
    }

    static bool endsEarly(const Rendering& rendering, Length length) {
        return rendering.isDifferent && length == Length::untilDifferent;
    }

    /// Returns the problem, or an empty text.
    static std::string describeLoad(const CpuLoad& load) {
        if (load.average > kMaxCpuLoad)
            return "the instrument needs too much processor time (" +
                   std::to_string(std::lround(load.average * 100.0)) + "% of real time, the limit is " +
                   std::to_string(std::lround(kMaxCpuLoad * 100.0)) +
                   "%): use fewer oscillators, filters or grains, or shorter releases";
        if (load.peak > kMaxPeakLoad)
            return "the instrument needs too much processor time in some short moments (" +
                   std::to_string(std::lround(load.peak * 100.0)) + "% of real time in several blocks of " +
                   std::to_string(kBlockSize) +
                   " samples): do the same work in each control period, and do less work at the start "
                   "of a note";
        return {};
    }

    void renderAll(CsoundInstrument& instrument, const Excerpt& excerpt, const KnobValues& knobs,
                   const Comparison::Reference* reference, Length length, Rendering& result) const {
        constexpr double kStopSeconds = 0.4;
        result.left.resize(static_cast<std::size_t>(excerpt.numSamples));
        result.right.resize(static_cast<std::size_t>(excerpt.numSamples));
        RenderBlock block;
        block.knobs = knobs;
        block.tempo = request_.tempo;
        std::optional<Comparison> comparison;
        if (reference != nullptr)
            comparison.emplace(*reference);
        result.isDifferent = false;
        const auto compare = [&](int numSamples) {
            if (comparison && !result.isDifferent)
                result.isDifferent = comparison->isAudibleIn(result, static_cast<std::size_t>(numSamples));
        };
        result.cpuLoad = play(instrument, excerpt, block, request_.sampleRate, kStopSeconds,
                              [&](RenderBlock& next, int position) {
                                  next.left = result.left.data() + position;
                                  next.right = result.right.data() + position;
                                  result.isStopped = mustStop();
                                  if (!result.isStopped)
                                      compare(position);
                                  return !result.isStopped && !endsEarly(result, length);
                              });
        const bool isTooSlow = result.cpuLoad.average > kMaxCpuLoad; // the end of the audio is then missing
        if (!result.isStopped && !instrument.failed() && !isTooSlow)
            compare(excerpt.numSamples);
    }

    const CheckRequest& request_;
    const double maxSeconds_;
    const std::chrono::steady_clock::time_point start_;
    std::mutex mutex_;
    std::vector<std::unique_ptr<CsoundInstrument>> instruments_; // after a reset, ready for a render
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

/// For the tests of the knobs, a note that sounds beyond the two bars ends with them. If not, its release
/// would be after the audio, and a knob for the release would seem to do nothing. Returns true if there is
/// such a note.
bool endLongNotes(Excerpt& excerpt, double sampleRate) {
    const double end = excerpt.numSamples / sampleRate - kTailSeconds;
    bool found = false;
    for (NoteEvent& note : excerpt.notes) {
        const double longest = end - note.sampleOffset / sampleRate;
        if (longest <= 0.0 || note.durationSeconds <= longest + 0.001)
            continue;
        note.durationSeconds = longest;
        found = true;
    }
    return found;
}

/// Two bars of the part, and their audio at the starting values.
struct Base {
    const Excerpt& excerpt;
    const Comparison::Reference& audio;
};

/// Finds the knobs that do not change the sound (K7), and the errors at the ends of their ranges (G5).
class KnobCheck {
public:
    /// `played` has the notes as they play. `ended` has the notes after endLongNotes(). Without a long note,
    /// it is null.
    KnobCheck(const Part& part, double sampleRate, Renderer& renderer, const Base& played, const Base* ended)
        : part_(part), sampleRate_(sampleRate), renderer_(renderer), played_(played), ended_(ended) {}

    void run(CheckResult& result) {
        std::vector<char> isSilent(part_.knobs.size(), 0); // char: some threads write
        TaskRunner().run(static_cast<int>(isSilent.size()), [&](int task) {
            const auto index = static_cast<std::size_t>(task);
            isSilent[index] = seemsSilent(index);
        });
        if (!isStopped_ && failures_.empty())
            examineSilentKnobs(isSilent, result);
        if (isStopped_)
            result.error = renderer_.stopReason();
        else if (!failures_.empty()) // the first knob, not the first render that ended (H3)
            result.error = failures_.begin()->second;
    }

private:
    using Length = Renderer::Length;
    enum class End { minimum, maximum };
    struct KnobEnd {
        std::size_t knob = 0;
        End end = End::minimum;
        auto operator<=>(const KnobEnd&) const = default;
    };

    /// The other knobs keep their starting values.
    KnobValues valuesAt(const KnobEnd& place) const {
        KnobValues values = startKnobs(part_);
        const Knob& knob = part_.knobs[place.knob];
        values[place.knob] = place.end == End::minimum ? knob.min : knob.max;
        return values;
    }

    Rendering render(const Excerpt& excerpt, const KnobValues& values,
                     const Comparison::Reference* reference = nullptr, Length length = Length::complete) {
        Rendering rendering = renderer_.run(excerpt, values, reference, length);
        if (rendering.isStopped)
            isStopped_ = true;
        return rendering;
    }

    void addFailure(const KnobEnd& place, const std::string& error) {
        const std::string number = std::to_string(place.knob + 1);
        const bool hasPages = part_.knobs.hasPages();
        const std::string name = hasPages ? displayPlace(place.knob, true) : "knob " + number;
        const std::lock_guard lock(mutex_);
        failures_.emplace(place, "with " + name + " (kK" + number + ", \"" + part_.knobs[place.knob].label +
                                     "\") at its " + (place.end == End::minimum ? "minimum: " : "maximum: ") +
                                     error);
    }

    /// Two complete renders, because an error can come later than the first audible difference. Each knob
    /// moves alone: a different knob at its end can hide the error (G5).
    bool seemsSilent(std::size_t index) {
        if (!hasEqualEnds(index, played_, Length::complete))
            return false;
        return ended_ == nullptr || hasEqualEnds(index, *ended_, Length::untilDifferent);
    }

    /// True if nobody can hear the knob between its minimum, its starting value and its maximum. False also
    /// after an error or a stop.
    bool hasEqualEnds(std::size_t index, const Base& base, Length length) {
        std::array<Rendering, 2> renderings;
        bool isEqual = true;
        for (const End end : {End::minimum, End::maximum}) {
            const KnobEnd place{index, end};
            Rendering& rendering = renderings[static_cast<std::size_t>(end)];
            rendering = render(base.excerpt, valuesAt(place), &base.audio, length);
            if (!rendering.error.empty())
                addFailure(place, rendering.error);
            isEqual = isEqual && rendering.error.empty() && !rendering.isStopped && !rendering.isDifferent;
            if (!isEqual && length == Length::untilDifferent)
                return false;
        }
        if (!isEqual)
            return false;
        // Two small differences from the base can be an audible difference together.
        const Comparison::Reference first(std::move(renderings[0]), sampleRate_);
        return !Comparison(first).isAudibleIn(renderings[1], renderings[1].left.size());
    }

    /// A different knob can hide a knob. For example, the size of a room has no effect if the level of the
    /// room starts at 0.
    void examineSilentKnobs(const std::vector<char>& isSilent, CheckResult& result) {
        std::vector<std::size_t> silent;
        for (std::size_t i = 0; i < isSilent.size(); ++i)
            if (isSilent[i])
                silent.push_back(i);
        TaskRunner().run(static_cast<int>(silent.size()), [&](int task) {
            const std::size_t index = silent[static_cast<std::size_t>(task)];
            result.knobEffects[index] = effectWithOthersInMiddle(index);
        });
    }

    KnobEffect effectWithOthersInMiddle(std::size_t index) {
        KnobValues values = startKnobs(part_);
        bool hasOtherLock = false;
        for (std::size_t i = 0; i < part_.knobs.size(); ++i) {
            const Knob& other = part_.knobs[i];
            if (!other.locked)
                values[i] = other.fromNormalised(0.5);
            hasOtherLock = hasOtherLock || (other.locked && i != index);
        }
        if (areEndsDifferent(index, values))
            return KnobEffect::audible;
        if (!hasOtherLock) // the next test would have the same values
            return KnobEffect::silent;
        for (std::size_t i = 0; i < part_.knobs.size(); ++i)
            values[i] = part_.knobs[i].fromNormalised(0.5);
        return areEndsDifferent(index, values) ? KnobEffect::hiddenByLock : KnobEffect::silent;
    }

    /// The other knobs are not at their starting values here. An error thus proves nothing about the part.
    bool areEndsDifferent(std::size_t index, KnobValues values) {
        values[index] = part_.knobs[index].min;
        const Excerpt& excerpt = (ended_ != nullptr ? *ended_ : played_).excerpt;
        Rendering low = render(excerpt, values);
        if (low.isStopped || !low.error.empty())
            return false;
        const Comparison::Reference reference(std::move(low), sampleRate_);
        values[index] = part_.knobs[index].max;
        return render(excerpt, values, &reference, Length::untilDifferent).isDifferent;
    }

    const Part& part_;
    const double sampleRate_;
    Renderer& renderer_;
    const Base& played_;
    const Base* const ended_;
    std::atomic<bool> isStopped_{false};
    std::mutex mutex_;
    std::map<KnobEnd, std::string> failures_;
};

} // namespace

CheckResult checkPart(const CheckRequest& request, double maxSeconds) {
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
    Renderer renderer(request, maxSeconds);
    // Returns false if the check must stop.
    const auto accept = [&](const Rendering& rendering) {
        result.error = rendering.isStopped ? renderer.stopReason() : rendering.error;
        return result.error.empty();
    };
    const auto measureLoad = [&](const Rendering& rendering) {
        result.cpuLoad = std::max(result.cpuLoad, rendering.cpuLoad.average);
        return accept(rendering);
    };
    const int firstBar = timeline.firstBar();
    const Excerpt firstBars = timeline.excerptFrom(firstBar);
    Rendering base = renderer.run(firstBars, startKnobs(request.part));
    if (!measureLoad(base))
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
        if (!measureLoad(renderer.run(timeline.excerptFrom(densest), startKnobs(request.part))))
            return result;
    const Comparison::Reference playedAudio(std::move(base), request.sampleRate);
    const Base played{firstBars, playedAudio};
    std::optional<Comparison::Reference> endedAudio;
    std::optional<Base> ended;
    Excerpt endedBars = firstBars;
    if (endLongNotes(endedBars, request.sampleRate)) {
        Rendering rendering = renderer.run(endedBars, startKnobs(request.part));
        if (!accept(rendering))
            return result;
        ended.emplace(endedBars, endedAudio.emplace(std::move(rendering), request.sampleRate));
    }
    KnobCheck(request.part, request.sampleRate, renderer, played, ended ? &*ended : nullptr).run(result);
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
