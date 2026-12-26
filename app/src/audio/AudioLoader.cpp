#include "audio/AudioLoader.h"
#include "audio/AudioFileReader.h"
#include "octet/analysis/ClipAnalysis.h"
#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

namespace octet {
namespace {

constexpr double kSilentPeak = -50.0; // dBFS

double limitedStart(double start, double duration) {
    return std::isfinite(start) ? std::clamp(start, 0.0, duration - kMinClipSeconds) : 0.0;
}

double peakOf(const std::vector<float>& samples) {
    const auto range =
        juce::FloatVectorOperations::findMinAndMax(samples.data(), static_cast<int>(samples.size()));
    return juce::Decibels::gainToDecibels(static_cast<double>(std::max(-range.getStart(), range.getEnd())),
                                          kLowestDecibels);
}

/// The values and the model need the mono mix. If one channel is the opposite of the other one, the mix is
/// silent. The louder channel is then the clip, and only the stereo width stays from both.
ClipMeasurements measure(AudioFileReader::Clip& clip, const std::atomic<bool>& isCancelled) {
    const auto values = measureClip(clip.left, clip.right, &isCancelled);
    const double left = peakOf(clip.left);
    const double right = peakOf(clip.right);
    if (values.peak >= kSilentPeak || std::max(left, right) < kSilentPeak)
        return values;
    if (left < right)
        clip.left = clip.right;
    else
        clip.right = clip.left;
    auto valuesOfOne = measureClip(clip.left, clip.right, &isCancelled);
    valuesOfOne.stereoWidth = values.stereoWidth;
    return valuesOfOne;
}

void readAndMeasure(AudioResult& result, const std::atomic<bool>& isCancelled) {
    AudioSource& source = result.source;
    AudioFileReader reader(source.path, isCancelled);
    result.error = reader.problem();
    if (!result.error.empty())
        return;
    const bool isSameFile = source.size == reader.size() && source.changeTime == reader.changeTime();
    if (source.overview.empty() || !isSameFile) {
        source.size = reader.size();
        source.changeTime = reader.changeTime();
        source.duration = reader.duration();
        source.overview = reader.readOverview();
        result.error = reader.problem();
        if (!result.error.empty() || isCancelled) {
            source.overview.clear(); // it is not complete, and the next job must not keep it
            return;
        }
    }
    source.start = limitedStart(source.start, source.duration);
    auto clip = reader.readClip(source.start);
    result.error = reader.problem();
    if (!result.error.empty() || isCancelled)
        return;
    result.values = measure(clip, isCancelled);
    result.isSilent = result.values.peak < kSilentPeak;
    if (result.isSilent)
        result.error = "This part of the file is silent. Select a different start.";
    else
        result.clip = std::make_shared<const AudioClip>(AudioClip{makeClipWav(clip.left, clip.right)});
}

} // namespace

AudioResult loadAudio(AudioSource source, const std::atomic<bool>& isCancelled) {
    AudioResult result;
    result.source = std::move(source);
    try {
        readAndMeasure(result, isCancelled);
    } catch (const std::bad_alloc&) {
        result.clip = nullptr;
        result.error = "There is not sufficient memory for this file.";
    }
    return result;
}

AudioLoader::~AudioLoader() {
    {
        const std::lock_guard lock(mutex_);
        isEnding_ = true;
        stopIf([](const auto&) { return true; });
    }
    wake_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

template <typename Condition> void AudioLoader::stopIf(Condition condition) {
    if (current_ != nullptr && condition(*current_))
        current_->isStopped = true;
    std::erase_if(waiting_, [&](const auto& job) { return condition(*job); });
}

void AudioLoader::start(std::uint64_t trackId, std::uint64_t job, AudioSource source) {
    auto next = std::make_shared<Job>();
    next->trackId = trackId;
    next->number = job;
    next->source = std::move(source);
    {
        const std::lock_guard lock(mutex_);
        stopIf([&](const Job& other) { return other.trackId == trackId; });
        waiting_.push_back(std::move(next));
        if (!thread_.joinable())
            thread_ = std::thread([this] { run(); });
    }
    wake_.notify_all();
}

void AudioLoader::keepOnly(const std::vector<std::uint64_t>& jobs) {
    const std::lock_guard lock(mutex_);
    stopIf([&](const Job& job) { return std::find(jobs.begin(), jobs.end(), job.number) == jobs.end(); });
}

std::vector<AudioLoader::Finished> AudioLoader::takeFinished() {
    const std::lock_guard lock(mutex_);
    return std::exchange(finished_, {});
}

void AudioLoader::run() {
    juce::Thread::setCurrentThreadName("GrooveLM audio loader");
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return isEnding_ || !waiting_.empty(); });
        if (isEnding_)
            return;
        current_ = std::move(waiting_.front());
        waiting_.pop_front();
        lock.unlock();
        const juce::ScopedAutoReleasePool pool; // for the decoders of macOS
        AudioResult result = loadAudio(current_->source, current_->isStopped);
        lock.lock();
        if (!current_->isStopped)
            finished_.push_back({current_->trackId, current_->number, std::move(result)});
        current_ = nullptr;
    }
}

} // namespace octet
