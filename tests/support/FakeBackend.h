// A backend for tests. The test decides what each check and each load does, and when it ends. No sleeps.
#pragma once
#include "FakeClock.h"
#include "FakeInstrument.h"
#include "octet/core/Backend.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace octet::test {

/// Stops the threads that go through it until the test opens it.
class Gate {
public:
    void close() {
        const std::lock_guard lock(mutex_);
        open_ = false;
    }
    void open() {
        {
            const std::lock_guard lock(mutex_);
            open_ = true;
        }
        changed_.notify_all();
    }
    /// Waits until `count` threads are at the closed gate. False after ten seconds.
    bool waitForArrivals(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds(10), [&] { return waiting_ >= count; });
    }
    /// Returns when the gate is open, or when `cancelled` is true.
    void pass(const std::atomic<bool>* cancelled = nullptr) {
        std::unique_lock lock(mutex_);
        ++waiting_;
        changed_.notify_all();
        while (!open_ && !(cancelled != nullptr && *cancelled))
            changed_.wait_for(lock, std::chrono::milliseconds(1));
        --waiting_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool open_ = true;
    int waiting_ = 0;
};

/// What the test knows about one loaded instrument, also after its end.
struct FakeLoad {
    std::string title;
    double tempo = 0.0;
    PlaybackSettings settings;
    FakeInstrument* instrument = nullptr; // valid while isAlive
    std::atomic<bool> isAlive{true};
    std::atomic<bool> hasFailed{false}; // set it to simulate a runtime error
};

/// Plays a decaying tone. Its output depends only on the part, the notes and the knobs.
class FakeBackendInstrument : public FakeInstrument {
public:
    FakeBackendInstrument(Options options, std::shared_ptr<FakeLoad> load)
        : FakeInstrument(std::move(options)), load_(std::move(load)) {}
    ~FakeBackendInstrument() override { load_->isAlive = false; }
    bool failed() const noexcept override { return load_->hasFailed; }

private:
    std::shared_ptr<FakeLoad> load_;
};

class FakeBackend : public Backend {
public:
    explicit FakeBackend(std::string id = "fake", FakeSound sound = FakeSound::tone)
        : id_(std::move(id)), sound_(sound) {}

    // --- the test controls these; all are safe from any thread ---
    Gate checkGate;
    Gate loadGate;
    void setCheckError(std::string error) { set(checkError_, std::move(error)); } // empty: checks pass
    void setLoadError(std::string error) { set(loadError_, std::move(error)); }   // empty: loads work
    void setUnavailable(std::string reason) { set(unavailable_, std::move(reason)); }
    void setGain(double gain) { set(gain_, gain); }
    /// The result of each check, and of each load that measures.
    void setCpuLoad(double load) { set(cpuLoad_, load); }
    /// The result of each load that measures.
    void setPeakLoad(double load) { set(peakLoad_, load); }
    /// Each new instrument moves the FakeClock by this part of the time that it renders.
    void setRenderLoad(double load) { set(renderLoad_, load); }
    /// The other knobs of the part are audible.
    void setSilentKnobs(const std::vector<std::size_t>& knobs) { setKnobEffects(KnobEffect::silent, knobs); }
    void setHiddenKnobs(const std::vector<std::size_t>& knobs) {
        setKnobEffects(KnobEffect::hiddenByLock, knobs);
    }
    void setThrows(bool throws) { set(throws_, throws); }
    void setModules(std::vector<SoundModule> modules) { set(modules_, std::move(modules)); } // of each code

    // --- what the controller did ---
    int checks() const { return get(checks_); }
    int cancelledChecks() const { return get(cancelledChecks_); }
    /// The part of the newest check.
    Part lastCheckedPart() const { return get(lastCheckedPart_); }
    double lastCheckTempo() const { return get(lastCheckTempo_); }
    int loadCalls() const { return get(loadCalls_); } // with the loads that fail
    int loadCount() const { return static_cast<int>(loads().size()); }
    std::vector<std::shared_ptr<FakeLoad>> loads() const { return get(loads_); }
    int liveInstruments() const {
        const auto all = loads();
        return static_cast<int>(
            std::count_if(all.begin(), all.end(), [](const auto& load) { return load->isAlive.load(); }));
    }
    /// The newest load of a part with that title, or null.
    std::shared_ptr<FakeLoad> lastLoad(const std::string& title) const {
        const auto all = loads();
        const auto found =
            std::find_if(all.rbegin(), all.rend(), [&](const auto& load) { return load->title == title; });
        return found == all.rend() ? nullptr : *found;
    }

    // --- Backend ---
    BackendInfo info() const override { return {id_, "Fake " + id_, "1", {true, true, false, false, true}}; }
    std::string unavailableReason() const override { return get(unavailable_); }
    std::string referenceText() const override { return "Reference of " + id_; }
    std::vector<TrackVersion> examples() const override {
        std::vector<TrackVersion> list;
        for (int i = 1; i <= 5; ++i) {
            TrackVersion version;
            version.prompt = "example prompt " + std::to_string(i);
            version.backendId = id_;
            version.part = makePart("Example " + std::to_string(i));
            list.push_back(std::move(version));
        }
        return list;
    }

    /// Removes each line that starts with ';'.
    TrackCode withoutComments(const TrackCode& code) const override {
        TrackCode result = code;
        for (CodeSection& section : result) {
            std::istringstream lines(std::exchange(section.text, {}));
            for (std::string line; std::getline(lines, line);)
                if (!line.starts_with(';'))
                    section.text += line + '\n';
        }
        return result;
    }

    std::vector<SoundModule> modules(const TrackCode&) const override { return get(modules_); }

    CheckResult check(const CheckRequest& request) override {
        set(lastCheckTempo_, request.tempo);
        set(lastCheckedPart_, request.part);
        add(checks_);
        checkGate.pass(request.cancelled);
        throwIfNecessary();
        CheckResult result;
        if (request.cancelled != nullptr && *request.cancelled) {
            add(cancelledChecks_);
            result.error = "cancelled";
            return result;
        }
        result.error = get(checkError_);
        result.ok = result.error.empty();
        result.gain = get(gain_);
        result.cpuLoad = get(cpuLoad_);
        result.knobEffects = get(knobEffects_);
        return result;
    }

    LoadResult load(const Part& part, double tempo, const PlaybackSettings& settings) override {
        add(loadCalls_);
        loadGate.pass();
        throwIfNecessary();
        if (std::string error = get(loadError_); !error.empty())
            return {nullptr, std::move(error), 0.0};
        FakeInstrument::Options options;
        options.sound = sound_;
        options.sampleRate = settings.sampleRate;
        options.onRender = [seconds = get(renderLoad_) / settings.sampleRate](int samples) {
            FakeClock::moveSeconds(seconds * samples);
        };
        auto record = std::make_shared<FakeLoad>();
        record->title = part.title;
        record->tempo = tempo;
        record->settings = settings;
        auto instrument = std::make_unique<FakeBackendInstrument>(options, record);
        record->instrument = instrument.get();
        const std::lock_guard lock(mutex_);
        loads_.push_back(std::move(record));
        return {std::move(instrument),
                {},
                settings.measureLoad ? cpuLoad_ : 0.0,
                settings.measureLoad ? peakLoad_ : 0.0};
    }

    /// Four notes in one bar. Each knob has a range from 0 to 1 and starts at 0.5. The first four knobs have
    /// the same meaning in a part with 4 and in a part with 16 knobs (F7).
    static Part makePart(std::string title, int numKnobs = kKnobCount) {
        Part part;
        part.knobs = KnobList(numKnobs);
        part.title = std::move(title);
        part.code = {{"voice", "a voice"}, {"fx", "an effect"}};
        part.bars = 1;
        part.steps = kStepsPerBar;
        part.gain = 0.5;
        part.notes = {{0.0, 0.25, 60, 0.8}, {1.0, 0.25, 63, 0.7}, {2.0, 0.25, 67, 0.6}, {3.0, 0.25, 70, 0.5}};
        for (std::size_t i = 0; i < part.knobs.size(); ++i)
            part.knobs[i].label = "Knob " + std::string(1, static_cast<char>('A' + i));
        return part;
    }

private:
    void setKnobEffects(KnobEffect effect, const std::vector<std::size_t>& knobs) {
        const std::lock_guard lock(mutex_);
        std::replace(knobEffects_.begin(), knobEffects_.end(), effect, KnobEffect::audible);
        for (const std::size_t knob : knobs)
            knobEffects_.at(knob) = effect;
    }
    template <typename T> T get(const T& value) const {
        const std::lock_guard lock(mutex_);
        return value;
    }
    template <typename T> void set(T& target, T value) {
        const std::lock_guard lock(mutex_);
        target = std::move(value);
    }
    void add(int& counter) {
        const std::lock_guard lock(mutex_);
        ++counter;
    }
    void throwIfNecessary() const {
        if (get(throws_))
            throw std::runtime_error("The fake backend threw");
    }

    const std::string id_;
    const FakeSound sound_;
    mutable std::mutex mutex_;
    std::string checkError_;
    std::string loadError_;
    std::string unavailable_;
    double gain_ = 0.75;
    double cpuLoad_ = 0.0;
    double peakLoad_ = 0.0;
    double renderLoad_ = 0.0;
    std::array<KnobEffect, kKnobCount> knobEffects_{};
    std::vector<SoundModule> modules_;
    bool throws_ = false;
    int checks_ = 0;
    int cancelledChecks_ = 0;
    int loadCalls_ = 0;
    double lastCheckTempo_ = 0.0;
    Part lastCheckedPart_;
    std::vector<std::shared_ptr<FakeLoad>> loads_;
};

} // namespace octet::test
