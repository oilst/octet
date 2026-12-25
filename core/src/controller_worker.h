// The slow work of the SessionController: checks and loads, away from the message thread.
#pragma once
#include "octet/core/Backend.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace octet {

/// One check or load, with copies of all data that it needs.
struct Job {
    enum class Kind { check, load };

    Kind kind = Kind::load;
    std::uint64_t trackId = 0;
    /// Different for each job. The controller drops a result if its track waits for a different generation.
    std::uint64_t generation = 0;
    Backend* backend = nullptr;
    Part part;
    double tempo = 120.0;
    PlaybackSettings settings;
    std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
};

struct JobResult {
    Job::Kind kind = Job::Kind::load;
    std::uint64_t trackId = 0;
    std::uint64_t generation = 0;
    PlaybackSettings settings; // of the job
    CheckResult check;
    LoadResult load;
};

/// Never throws: a problem in a backend becomes the error of the result (Q9).
inline JobResult runJob(const Job& job) {
    JobResult result;
    result.kind = job.kind;
    result.trackId = job.trackId;
    result.generation = job.generation;
    result.settings = job.settings;
    std::string& error = job.kind == Job::Kind::check ? result.check.error : result.load.error;
    try {
        if (job.kind == Job::Kind::check)
            result.check =
                job.backend->check({job.part, job.tempo, job.settings.sampleRate, job.cancelled.get()});
        else
            result.load = job.backend->load(job.part, job.tempo, job.settings);
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
        error = "The backend had an unknown error.";
    }
    return result;
}

/// Runs the jobs on temporary threads and waits for all of them. It does not use the Worker, so it never
/// waits for work that is in the queue. The results have the order of the jobs.
inline std::vector<JobResult> runInParallel(const std::vector<Job>& jobs) {
    std::vector<JobResult> results(jobs.size());
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
        for (std::size_t i = next++; i < jobs.size(); i = next++)
            results[i] = runJob(jobs[i]);
    };
    const std::size_t count =
        std::min(jobs.size(), static_cast<std::size_t>(std::max(1u, std::thread::hardware_concurrency())));
    std::vector<std::thread> threads;
    threads.reserve(count);
    try {
        while (threads.size() < count)
            threads.emplace_back(work);
    } catch (const std::system_error&) { // the system has no more threads; the others do the work
    }
    if (threads.empty())
        work();
    for (std::thread& thread : threads)
        thread.join();
    return results;
}

/// One thread with a queue. All public functions belong to the message thread.
class Worker {
public:
    Worker() : thread_([this] { run(); }) {}
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    ~Worker() {
        {
            const std::lock_guard lock(mutex_);
            stop_ = true;
            queue_.clear();
            if (running_)
                *running_ = true;
        }
        wake_.notify_all();
        thread_.join();
    }

    void submit(Job job) {
        {
            const std::lock_guard lock(mutex_);
            queue_.push_back(std::move(job));
        }
        wake_.notify_all();
    }

    /// Removes the job from the queue, or tells it to stop. Does not wait.
    void cancel(std::uint64_t generation) {
        const std::lock_guard lock(mutex_);
        if (running_ && runningGeneration_ == generation)
            *running_ = true;
        std::erase_if(queue_, [&](const Job& job) { return job.generation == generation; });
    }

    std::vector<JobResult> takeResults() {
        const std::lock_guard lock(mutex_);
        return std::exchange(results_, {});
    }

    /// Also true while results wait for takeResults().
    bool isBusy() const {
        const std::lock_guard lock(mutex_);
        return running_ || !queue_.empty() || !results_.empty();
    }

    void waitUntilIdle() {
        std::unique_lock lock(mutex_);
        idle_.wait(lock, [&] { return !running_ && queue_.empty(); });
    }

private:
    void run() {
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (stop_)
                return;
            const Job job = std::move(queue_.front());
            queue_.pop_front();
            running_ = job.cancelled;
            runningGeneration_ = job.generation;
            lock.unlock();

            JobResult result = runJob(job);
            const bool isUseful = !*job.cancelled;
            if (!isUseful)
                result = {}; // unloads the instrument without the lock

            lock.lock();
            if (isUseful)
                results_.push_back(std::move(result));
            running_.reset();
            if (queue_.empty())
                idle_.notify_all();
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    std::deque<Job> queue_;
    std::vector<JobResult> results_;
    std::shared_ptr<std::atomic<bool>> running_; // the cancel flag of the job that runs, or null
    std::uint64_t runningGeneration_ = 0;
    bool stop_ = false;
    std::thread thread_; // last: it uses all other members
};

} // namespace octet
