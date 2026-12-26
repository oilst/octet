// The process and the pipes that child_process.cpp and child_dialogue.cpp share.
#pragma once
#include "child_process.h"
#include "posix_io.h"
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>

namespace octet::agent {

/// A child process that always ends and is always reaped, also after an exception.
class Child {
public:
    Child(); // throws std::system_error
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() { stop(); }

    /// The process gets its own process group. Returns 0 or the error number.
    int start(const ChildCommand&, int input, int output, int errors);

    /// Can be read when the process has ended.
    int descriptor() const { return events_.get(); }
    bool hasEnded() const { return hasEnded_; }

    /// Asks the group to stop, and then forces it.
    void terminate();
    /// Kills the complete group and returns the exit code. The process is a zombie or runs until waitpid,
    /// so the system cannot give its number to a different group before.
    int stop();

private:
    Descriptor events_;
    pid_t pid_ = -1;
    bool hasEnded_ = false;
    int code_ = 128; // if the system does not tell the status
};

/// The three pipes of a child. A pipe that has no more use is closed.
class Streams {
public:
    Streams(); // throws std::system_error

    int start(Child&, const ChildCommand&);
    /// writeInput() sends the text as soon as the program takes it.
    void addInput(std::string_view);
    /// The program sees the end of its input after the text.
    void endInput() { isInputComplete_ = true; }
    /// True if the program did not take the complete text yet.
    bool hasInput() const { return in_.write.isOpen() && sent_ < input_.size(); }
    /// False also if the program closed its input.
    bool isInputOpen() const { return in_.write.isOpen(); }
    bool isOutputOpen() const { return out_.read.isOpen(); }

    // For poll. The number is negative if there is nothing to do.
    int inputDescriptor() const { return hasInput() || isInputComplete_ ? in_.write.get() : -1; }
    int outputDescriptor() const { return out_.read.get(); }
    int errorDescriptor() const { return err_.read.get(); }

    // These functions never block.
    void writeInput();
    void readOutput(std::string& output);
    void readErrors(std::string& errors); // keeps only the end

private:
    std::string input_;
    std::size_t sent_ = 0; // of input_
    bool isInputComplete_ = false;
    Pipe in_, out_, err_;
};

/// Waits one time until something occurs, and then moves the data in all directions, so that a full pipe
/// never blocks. Returns why the program is at its end, or nothing if it continues.
std::optional<ChildResult::End> moveData(Streams&, const Child&, int wake, Deadline, ChildResult&);

} // namespace octet::agent
