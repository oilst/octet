#include "child_process.h"
#include "posix_io.h"
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/event.h>
#include <sys/wait.h>
#include <unistd.h>

namespace octet::agent {
namespace {

constexpr std::size_t kMaxOutputBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxErrorBytes = 8 * 1024;
constexpr std::chrono::milliseconds kStopTime{500}; // between SIGTERM and SIGKILL

std::vector<char*> pointers(const std::vector<std::string>& texts) {
    std::vector<char*> list;
    list.reserve(texts.size() + 1);
    for (const std::string& text : texts)
        list.push_back(const_cast<char*>(text.c_str())); // posix_spawn does not change it
    list.push_back(nullptr);
    return list;
}

class SpawnSettings {
public:
    SpawnSettings() {
        ::posix_spawnattr_init(&attributes);
        ::posix_spawn_file_actions_init(&actions);
    }
    SpawnSettings(const SpawnSettings&) = delete;
    SpawnSettings& operator=(const SpawnSettings&) = delete;
    ~SpawnSettings() {
        ::posix_spawn_file_actions_destroy(&actions);
        ::posix_spawnattr_destroy(&attributes);
    }

    posix_spawnattr_t attributes{};
    posix_spawn_file_actions_t actions{};
};

/// Its own process group, no descriptors of this app, and the default for all signals.
int spawn(const ChildCommand& command, int input, int output, int errors, pid_t& pid) {
    SpawnSettings settings;
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    ::posix_spawnattr_setpgroup(&settings.attributes, 0);
    ::posix_spawnattr_setsigmask(&settings.attributes, &none);
    ::posix_spawnattr_setsigdefault(&settings.attributes, &all);
    const int flags =
        POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_CLOEXEC_DEFAULT;
    if (const int error = ::posix_spawnattr_setflags(&settings.attributes, static_cast<short>(flags)))
        return error;
    for (const auto& [from, to] :
         {std::pair(input, STDIN_FILENO), std::pair(output, STDOUT_FILENO), std::pair(errors, STDERR_FILENO)})
        if (const int error = ::posix_spawn_file_actions_adddup2(&settings.actions, from, to))
            return error;
    if (const int error = ::posix_spawn_file_actions_addchdir_np(&settings.actions, command.folder.c_str()))
        return error;

    std::vector<std::string> arguments{command.executable};
    arguments.insert(arguments.end(), command.arguments.begin(), command.arguments.end());
    return ::posix_spawn(&pid, command.executable.c_str(), &settings.actions, &settings.attributes,
                         pointers(arguments).data(), pointers(command.environment).data());
}

/// A child process that always ends and is always reaped, also after an exception.
class Child {
public:
    Child() : events_(::kqueue()) {
        if (!events_.isOpen())
            throwError("kqueue");
        setCloseOnExec(events_.get());
    }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() { stop(); }

    int start(const ChildCommand& command, int input, int output, int errors) {
        const int error = spawn(command, input, output, errors, pid_);
        if (error != 0) {
            pid_ = -1;
            return error;
        }
        struct kevent change{};
        EV_SET(&change, pid_, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, nullptr);
        // It fails if the process has already ended.
        hasEnded_ = ::kevent(events_.get(), &change, 1, nullptr, 0, nullptr) != 0;
        return 0;
    }

    /// Can be read when the process has ended.
    int descriptor() const { return events_.get(); }
    bool hasEnded() const { return hasEnded_; }

    /// Asks the group to stop, and then forces it.
    void terminate() {
        if (pid_ < 0)
            return;
        ::kill(-pid_, SIGTERM);
        if (!hasEnded_)
            waitFor(events_.get(), POLLIN, -1, after(kStopTime));
        stop();
    }

    /// Kills the complete group and returns the exit code. The process is a zombie or runs until waitpid,
    /// so the system cannot give its number to a different group before.
    int stop() {
        if (pid_ < 0)
            return code_;
        ::kill(-pid_, SIGKILL);
        int status = 0;
        pid_t result = 0;
        do
            result = ::waitpid(pid_, &status, 0);
        while (result < 0 && errno == EINTR);
        pid_ = -1;
        if (result > 0)
            code_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        return code_;
    }

private:
    Descriptor events_;
    pid_t pid_ = -1;
    bool hasEnded_ = false;
    int code_ = 128; // if the system does not tell the status
};

/// The three pipes of a child. A pipe that has no more use is closed.
class Streams {
public:
    explicit Streams(std::string_view input) : input_(input) {
        for (Pipe* pipe : {&in_, &out_, &err_})
            *pipe = makePipe();
        setNonBlocking(in_.write.get());
        setNonBlocking(out_.read.get());
        setNonBlocking(err_.read.get());
        ::fcntl(in_.write.get(), F_SETNOSIGPIPE, 1); // the program can end before it reads its input
    }

    int start(Child& child, const ChildCommand& command) {
        const int error = child.start(command, in_.read.get(), out_.write.get(), err_.write.get());
        in_.read.close();
        out_.write.close();
        err_.write.close();
        return error;
    }

    int inputDescriptor() const { return in_.write.get(); }
    int outputDescriptor() const { return out_.read.get(); }
    int errorDescriptor() const { return err_.read.get(); }

    void writeInput() {
        while (in_.write.isOpen()) {
            if (input_.empty())
                return in_.write.close();
            const auto count = ::write(in_.write.get(), input_.data(), input_.size());
            if (count > 0)
                input_.remove_prefix(static_cast<std::size_t>(count));
            else if (count < 0 && errno == EAGAIN)
                return;
            else if (count == 0 || errno != EINTR)
                return in_.write.close(); // the program does not read its input
        }
    }
    void readOutput(std::string& output) { readSome(out_.read, output, kMaxOutputBytes + 1); }
    void readErrors(std::string& errors) {
        readSome(err_.read, errors, std::string::npos);
        if (errors.size() > kMaxErrorBytes)
            errors.erase(0, errors.size() - kMaxErrorBytes);
    }

private:
    /// Reads at least all bytes that were in the pipe, because a pipe has at most 64 KB. It has a limit, so
    /// that a fast writer cannot keep the thread here.
    static void readSome(Descriptor& pipe, std::string& text, std::size_t limit) {
        std::array<char, 16384> buffer;
        std::size_t total = 0;
        while (pipe.isOpen() && total < 4 * 65536 && text.size() < limit) {
            const auto count = ::read(pipe.get(), buffer.data(), buffer.size());
            if (count > 0) {
                text.append(buffer.data(), static_cast<std::size_t>(count));
                total += static_cast<std::size_t>(count);
            } else if (count < 0 && errno == EAGAIN) {
                return;
            } else if (count == 0 || errno != EINTR) {
                pipe.close();
            }
        }
    }

    std::string_view input_;
    Pipe in_, out_, err_;
};

/// Moves the data until the program ends. Returns why it stopped to do so.
ChildResult::End transfer(Streams& streams, const Child& child, int wake, Deadline deadline,
                          ChildResult& result) {
    for (;;) {
        // poll ignores the descriptors that are closed, because their number is negative.
        std::array<pollfd, 5> entries{{{wake, POLLIN, 0},
                                       {child.descriptor(), POLLIN, 0},
                                       {streams.inputDescriptor(), POLLOUT, 0},
                                       {streams.outputDescriptor(), POLLIN, 0},
                                       {streams.errorDescriptor(), POLLIN, 0}}};
        const int timeout = child.hasEnded() ? 0 : remainingMilliseconds(deadline);
        if (::poll(entries.data(), entries.size(), timeout) < 0) {
            if (errno == EINTR)
                continue;
            throwError("poll");
        }
        if (entries[0].revents != 0)
            return ChildResult::End::cancelled;
        const bool hasEnded = child.hasEnded() || entries[1].revents != 0;
        streams.writeInput();
        streams.readOutput(result.output);
        streams.readErrors(result.errors);
        if (result.output.size() > kMaxOutputBytes)
            return ChildResult::End::tooMuchOutput;
        // A child process of the program can keep the pipes open. Do not wait for it.
        if (hasEnded)
            return ChildResult::End::exited;
        if (std::chrono::steady_clock::now() >= deadline)
            return ChildResult::End::timedOut;
    }
}

} // namespace

ChildResult runChild(const ChildCommand& command, CancelToken& token) {
    ChildResult result;
    const WakePipe wake;
    const CancelToken::Scope scope(token, [&wake] { wake.signal(); });
    Streams streams(command.input);
    Child child;
    const Deadline deadline = after(command.limit);
    if (const int error = streams.start(child, command); error != 0) {
        result.end = ChildResult::End::notStarted;
        result.code = error;
        return result;
    }
    result.end = transfer(streams, child, wake.descriptor(), deadline, result);
    if (result.end != ChildResult::End::exited)
        child.terminate();
    result.code = child.stop();
    return result;
}

} // namespace octet::agent
