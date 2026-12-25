// Starts one program, gives it a text, and collects what it writes. Nothing of it stays afterwards.
#pragma once
#include "octet/core/CancelToken.h"
#include <chrono>
#include <string>
#include <vector>

namespace octet::agent {

struct ChildCommand {
    std::string executable; // an absolute path
    std::vector<std::string> arguments;
    std::vector<std::string> environment;
    std::string folder;
    std::string input; // for stdin
    std::chrono::milliseconds limit{0};
};

struct ChildResult {
    enum class End { exited, notStarted, cancelled, timedOut, tooMuchOutput };
    End end = End::exited;
    /// The exit code, or 128 plus the signal. For `notStarted`, the error number.
    int code = 0;
    std::string output;
    std::string errors; // the end of stderr
};

/// Returns after the program ended. Then it stops all other processes of its process group. Throws
/// std::system_error if the system has no more descriptors.
ChildResult runChild(const ChildCommand&, CancelToken&);

} // namespace octet::agent
