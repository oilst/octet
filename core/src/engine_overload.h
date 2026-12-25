// Finds the slot that needs too much processor time, before the audio of the host stops for a long time.
#pragma once
#include "octet/core/Engine.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <numeric>
#include <utility>

namespace octet {

struct OverloadFinding {
    int slot = -1;          // -1: no overload
    bool isCurrent = false; // the current instrument needs more time than the tails
};

/// Finds instruments that need more than real time on average, but do their work in short bursts.
///
/// It divides the audio into parts of half a second and looks at the last eight parts. A finding has two
/// conditions, so that some interruptions by the system are not a finding:
/// - At least four parts need more time than their audio.
/// - All parts together need more time than their audio, also without the part that needs the most time.
class LongOverload {
public:
    static constexpr double kPartSeconds = 0.5;
    static constexpr std::size_t kParts = 8;
    static constexpr int kMinSlowParts = 4;

    void add(std::size_t slot, double current, double tails) noexcept {
        slots_[slot].current += current;
        slots_[slot].tails += tails;
        parts_[part_].render += current + tails;
    }

    OverloadFinding endStep(double audioSeconds) noexcept {
        parts_[part_].audio += audioSeconds;
        if (parts_[part_].audio < kPartSeconds)
            return {};
        const OverloadFinding finding = isOverloaded() ? mostExpensive() : OverloadFinding{};
        part_ = (part_ + 1) % kParts;
        parts_[part_] = {};
        slots_ = {};
        return finding;
    }

private:
    struct Part {
        double audio = 0.0;
        double render = 0.0;
        bool isSlow() const noexcept { return render > audio; }
    };
    struct Slot {
        double current = 0.0;
        double tails = 0.0;
        double total() const noexcept { return current + tails; }
    };

    bool isOverloaded() const noexcept {
        double audio = 0.0;
        double render = 0.0;
        double slowest = 0.0;
        for (const Part& part : parts_) {
            audio += part.audio;
            render += part.render;
            slowest = std::max(slowest, part.render);
        }
        return parts_[part_].isSlow() && render - slowest > audio &&
               std::count_if(parts_.begin(), parts_.end(), [](const Part& p) { return p.isSlow(); }) >=
                   kMinSlowParts;
    }

    /// In the last part.
    OverloadFinding mostExpensive() const noexcept {
        const auto worst = std::max_element(
            slots_.begin(), slots_.end(), [](const Slot& a, const Slot& b) { return a.total() < b.total(); });
        return {static_cast<int>(worst - slots_.begin()), worst->current >= worst->tails};
    }

    std::array<Part, kParts> parts_{};
    std::array<Slot, kMaxTracks> slots_{};
    std::size_t part_ = 0; // the one that is not complete
};

/// Compares the render time of all slots with the time that the audio lasts, in windows of about half a
/// second. The clock shows real time, and the system can interrupt the audio thread. Two rules make sure that
/// an interruption does not stop a correct instrument:
/// - A window has steps. A step is one block, or some small blocks together. In each step, a slot counts with
///   four times its usual load at most. Its usual load is the average load of the other steps.
/// - Only an overload in two windows in sequence is a finding.
///
/// The first rule also hides an instrument that does all its work in a few steps. LongOverload finds it.
///
/// An instrument that needs several times real time makes each block long. The limit then has no effect, and
/// two windows end after about one second of real time. All functions belong to the audio thread.
class OverloadMeter {
public:
    static constexpr double kWindowSeconds = 0.5;
    static constexpr double kStepSeconds = 0.01;
    static constexpr std::size_t kMinSteps = 2;
    static constexpr std::size_t kMaxSteps = 64; // more than the steps of the longest window
    static constexpr double kMostOfUsual = 4.0;
    /// A window without an overload ends after this render time. If the load becomes high in the middle of a
    /// window, the usual loads before it then go away.
    static constexpr double kMaxRenderSeconds = 0.75;

    using Steps = std::array<double, kMaxSteps>; // in seconds

    /// The render time of one part of a slot.
    class RenderCost {
    public:
        void add(double seconds) noexcept { now_ += seconds; }
        /// The time of a voice that becomes a tail goes with it.
        void take(RenderCost& other) noexcept {
            now_ += other.now_;
            std::transform(steps_.begin(), steps_.end(), other.steps_.begin(), steps_.begin(), std::plus<>{});
            other = {};
        }

    private:
        friend class OverloadMeter;
        double endStep(std::size_t step) noexcept {
            steps_[step] = now_;
            return std::exchange(now_, 0.0);
        }
        /// The time in the window, with the limit for each step.
        double limited(const Steps& audio, double audioTotal, std::size_t count) const noexcept {
            const double total = std::accumulate(steps_.begin(), steps_.begin() + count, 0.0);
            double sum = 0.0;
            for (std::size_t i = 0; i < count; ++i) {
                const double usualLoad = (total - steps_[i]) / (audioTotal - audio[i]);
                sum += std::min(steps_[i], kMostOfUsual * usualLoad * audio[i]);
            }
            return sum;
        }

        double now_ = 0.0; // of the step that is not complete
        Steps steps_{};
    };
    struct SlotCost {
        RenderCost current;
        RenderCost tails;
    };
    using Finding = OverloadFinding;

    void restart() noexcept {
        startWindow();
        wasOverloaded_ = false;
        long_ = {};
    }
    SlotCost& slot(std::size_t index) noexcept { return slots_[index]; }

    /// Call it after each block.
    Finding endBlock(double blockSeconds) noexcept {
        audio_[step_] += blockSeconds;
        if (audio_[step_] < kStepSeconds)
            return {};
        audioTotal_ += audio_[step_];
        for (std::size_t i = 0; i < slots_.size(); ++i) {
            const double current = slots_[i].current.endStep(step_);
            const double tails = slots_[i].tails.endStep(step_);
            renderTotal_ += current + tails;
            long_.add(i, current, tails);
        }
        const Finding longFinding = long_.endStep(audio_[step_]);
        ++step_;
        const bool isLong = std::max(audioTotal_, renderTotal_) >= kWindowSeconds;
        const Finding finding = step_ >= kMinSteps && isLong ? endWindow() : Finding{};
        if (finding.slot < 0 && longFinding.slot < 0)
            return {};
        long_ = {}; // the other instruments get a new start
        return finding.slot >= 0 ? finding : longFinding;
    }

private:
    void startWindow() noexcept {
        slots_ = {};
        audio_ = {};
        audioTotal_ = 0.0;
        renderTotal_ = 0.0;
        step_ = 0;
    }

    /// If the limited time is too short for a decision, the window continues.
    Finding endWindow() noexcept {
        double total = 0.0;
        double highest = 0.0;
        Finding worst;
        for (std::size_t i = 0; i < slots_.size(); ++i) {
            const double current = slots_[i].current.limited(audio_, audioTotal_, step_);
            const double tails = slots_[i].tails.limited(audio_, audioTotal_, step_);
            total += current + tails;
            if (current + tails > highest) {
                highest = current + tails;
                worst = {static_cast<int>(i), current >= tails};
            }
        }
        const bool overload = total > std::max(kWindowSeconds, audioTotal_);
        const bool isComplete = audioTotal_ >= kWindowSeconds || renderTotal_ >= kMaxRenderSeconds;
        if (!overload && !isComplete)
            return {};
        const bool isSecond = std::exchange(wasOverloaded_, overload);
        const Finding finding = overload && isSecond ? worst : Finding{};
        startWindow();
        return finding;
    }

    std::array<SlotCost, kMaxTracks> slots_{};
    Steps audio_{}; // the length of each step
    double audioTotal_ = 0.0;
    double renderTotal_ = 0.0;
    std::size_t step_ = 0;       // the one that is not complete
    bool wasOverloaded_ = false; // the last window
    LongOverload long_;
};

} // namespace octet
