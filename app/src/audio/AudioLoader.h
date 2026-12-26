// The thread that reads the audio files of the prompts and measures the clips (F5). Each processor has its
// own one. The owner is on the message thread. No lock here belongs to the audio thread (H7).
#pragma once
#include "octet/core/AudioReference.h"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace octet {

/// The work of one job. `source` needs only the path and the start. The start moves to the last possible one
/// if it is too late. If the duration and the overview are there, for example after a change of the start,
/// this reads only the clip. After a cancel, the result has no use.
AudioResult loadAudio(AudioSource source, const std::atomic<bool>& isCancelled);

class AudioLoader {
public:
    struct Finished {
        std::uint64_t trackId = 0;
        std::uint64_t job = 0;
        AudioResult result;
    };

    AudioLoader() = default;
    /// Stops the job that runs and waits for the thread. If the disk does not answer, this waits until the
    /// system gives an error.
    ~AudioLoader();
    AudioLoader(const AudioLoader&) = delete;
    AudioLoader& operator=(const AudioLoader&) = delete;

    /// `job` is the number from SessionController::startAudio. The job of this track from before stops.
    void start(std::uint64_t trackId, std::uint64_t job, AudioSource);
    /// Stops all other jobs, for example of a track that is gone. Their results never come.
    void keepOnly(const std::vector<std::uint64_t>& jobs);
    /// The jobs that ended since the last call.
    std::vector<Finished> takeFinished();

private:
    struct Job {
        std::uint64_t trackId = 0;
        std::uint64_t number = 0;
        AudioSource source;
        std::atomic<bool> isStopped{false};
    };
    template <typename Condition> void stopIf(Condition); // with mutex_
    void run();

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::shared_ptr<Job>> waiting_;
    std::shared_ptr<Job> current_; // null if the thread has no work
    std::vector<Finished> finished_;
    bool isEnding_ = false;
    std::thread thread_; // starts with the first job
};

} // namespace octet
