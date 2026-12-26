// Starts one program and talks to it in lines: it writes a line, reads some lines, and writes the next one.
// runChild() is for a program that gets its complete input at the start.
#pragma once
#include "child_process.h"
#include "child_streams.h"
#include "octet/core/CancelToken.h"
#include <optional>
#include <string>
#include <string_view>

namespace octet::agent {

/// For one thread. It has the same limits as runChild(): the time and the size of the output count for the
/// complete dialogue. Each call moves the data in all directions, so a full pipe cannot block both sides. A
/// cancel, a limit or the end of the program ends the dialogue. All calls then return at once.
class ChildDialogue {
public:
    /// Starts the program. The input of the command is the start of the dialogue. The token must live longer
    /// than the object, and it has no other Scope in this time. Throws std::system_error if the system has no
    /// more descriptors.
    ChildDialogue(const ChildCommand&, CancelToken&);

    /// Adds the line end. Returns when the program has the complete line. False: the program does not get it.
    bool write(std::string_view line);
    /// Waits for the next line and returns it without its end. The last line can be without a line end.
    /// Nothing: there are no more lines. The text is valid until the next call of a function.
    std::optional<std::string_view> readLine();
    /// Why the dialogue ended by itself, or nothing.
    std::optional<ChildResult::End> end() const { return end_; }

    /// Stops the program and all other processes of its group. The program gets `lastLine` before, if it can
    /// take it at once and has all lines before. The output of the result is empty. Its end is `exited` if
    /// the caller ended the dialogue. Call it one time, at the end.
    ChildResult finish(std::string_view lastLine = {});

private:
    void move();

    const WakePipe wake_;
    const CancelToken::Scope scope_;
    const Deadline deadline_;
    Streams streams_;
    Child child_; // after the pipes, so that the process ends first
    ChildResult result_;
    std::optional<ChildResult::End> end_;
    std::size_t nextLine_ = 0; // in result_.output
    std::size_t searched_ = 0; // there is no line end from nextLine_ to here
};

} // namespace octet::agent
