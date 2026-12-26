#include "child_process.h"
#include "child_streams.h"

namespace octet::agent {

ChildResult runChild(const ChildCommand& command, CancelToken& token) {
    ChildResult result;
    const WakePipe wake;
    const CancelToken::Scope scope(token, [&wake] { wake.signal(); });
    Streams streams;
    streams.addInput(command.input);
    streams.endInput();
    Child child;
    const Deadline deadline = after(command.limit);
    if (const int error = streams.start(child, command); error != 0) {
        result.end = ChildResult::End::notStarted;
        result.code = error;
        return result;
    }
    std::optional<ChildResult::End> end;
    while (!end)
        end = moveData(streams, child, wake.descriptor(), deadline, result);
    result.end = *end;
    if (result.end != ChildResult::End::exited)
        child.terminate();
    result.code = child.stop();
    return result;
}

} // namespace octet::agent
