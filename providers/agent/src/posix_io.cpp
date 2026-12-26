#include "posix_io.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>

namespace octet::agent {
namespace {

/// An app can start without standard descriptors. A pipe with the number 0, 1 or 2 would then mix with the
/// standard descriptors of the child process.
Descriptor aboveStandard(Descriptor descriptor) {
    if (descriptor.get() > STDERR_FILENO)
        return descriptor;
    Descriptor moved(::fcntl(descriptor.get(), F_DUPFD_CLOEXEC, STDERR_FILENO + 1));
    if (!moved.isOpen())
        throwError("dup");
    return moved;
}

bool wouldBlock(int error) {
    return error == EAGAIN || error == EWOULDBLOCK;
}

} // namespace

void Descriptor::close() {
    if (descriptor_ >= 0)
        ::close(std::exchange(descriptor_, -1));
}

void throwError(const char* action) {
    throw std::system_error(errno, std::generic_category(), action);
}

void setCloseOnExec(int descriptor) {
    ::fcntl(descriptor, F_SETFD, FD_CLOEXEC);
}

void setNonBlocking(int descriptor) {
    ::fcntl(descriptor, F_SETFL, ::fcntl(descriptor, F_GETFL) | O_NONBLOCK);
}

Pipe makePipe() {
    std::array<int, 2> ends{};
    if (::pipe(ends.data()) != 0)
        throwError("pipe");
    Descriptor read(ends[0]);
    Descriptor write(ends[1]);
    Pipe pipe{aboveStandard(std::move(read)), aboveStandard(std::move(write))};
    setCloseOnExec(pipe.read.get());
    setCloseOnExec(pipe.write.get());
    return pipe;
}

WakePipe::WakePipe() : pipe_(makePipe()) {
    setNonBlocking(pipe_.write.get());
}

void WakePipe::signal() const {
    // A full pipe is also a signal, so the result is not important.
    [[maybe_unused]] const auto count = ::write(pipe_.write.get(), "x", 1);
}

Deadline after(std::chrono::milliseconds time) {
    return std::chrono::steady_clock::now() + time;
}

int remainingMilliseconds(Deadline deadline) {
    const auto rest = deadline - std::chrono::steady_clock::now();
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(rest);
    return static_cast<int>(std::clamp<long long>(left.count(), 0, std::numeric_limits<int>::max()));
}

IoEnd waitFor(int descriptor, short events, int wake, Deadline deadline) {
    std::array<pollfd, 2> entries{{{descriptor, events, 0}, {wake, POLLIN, 0}}};
    for (;;) {
        const int count = ::poll(entries.data(), entries.size(), remainingMilliseconds(deadline));
        if (count < 0 && errno != EINTR)
            return IoEnd::failed;
        if (count > 0)
            return entries[1].revents != 0 ? IoEnd::cancelled : IoEnd::done;
        if (count == 0 && std::chrono::steady_clock::now() >= deadline)
            return IoEnd::timedOut;
    }
}

Descriptor makeSocket() {
    Descriptor socket(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!socket.isOpen())
        throwError("socket");
    prepareSocket(socket.get());
    return socket;
}

void prepareSocket(int descriptor) {
    setCloseOnExec(descriptor);
    setNonBlocking(descriptor);
    const int on = 1;
    ::setsockopt(descriptor, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
}

std::string makeAddress(const std::string& path, sockaddr_un& address) {
    address = {};
    address.sun_family = AF_UNIX;
    if (path.empty())
        return "GrooveLM does not know the path of the companion socket.";
    if (path.size() >= sizeof address.sun_path)
        return "The path of the companion socket is too long: " + path;
    std::memcpy(address.sun_path, path.data(), path.size());
    return {};
}

int connectTo(int socket, const sockaddr_un& address, int wake, Deadline deadline) {
    if (::connect(socket, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0)
        return 0;
    if (errno != EINPROGRESS && errno != EINTR)
        return errno;
    switch (waitFor(socket, POLLOUT, wake, deadline)) {
    case IoEnd::done:
        break;
    case IoEnd::cancelled:
        return ECANCELED;
    default:
        return ETIMEDOUT;
    }
    int error = 0;
    socklen_t size = sizeof error;
    return ::getsockopt(socket, SOL_SOCKET, SO_ERROR, &error, &size) == 0 ? error : errno;
}

IoEnd readLine(int socket, std::string& line, std::size_t limit, int wake, Deadline deadline) {
    line.clear();
    std::array<char, 16384> buffer;
    for (;;) {
        const auto count = ::recv(socket, buffer.data(), buffer.size(), 0);
        if (count == 0 || (count < 0 && errno == ECONNRESET))
            return IoEnd::closed;
        if (count > 0) {
            const std::string_view piece(buffer.data(), static_cast<std::size_t>(count));
            const std::size_t end = piece.find('\n');
            line += piece.substr(0, end);
            if (line.size() > limit)
                return IoEnd::tooLong;
            if (end != std::string_view::npos)
                return IoEnd::done;
        } else if (wouldBlock(errno)) {
            if (const IoEnd ready = waitFor(socket, POLLIN, wake, deadline); ready != IoEnd::done)
                return ready;
        } else if (errno != EINTR) {
            return IoEnd::failed;
        }
    }
}

IoEnd writeAll(int socket, std::string_view text, int wake, Deadline deadline) {
    while (!text.empty()) {
        const auto count = ::send(socket, text.data(), text.size(), 0);
        if (count > 0) {
            text.remove_prefix(static_cast<std::size_t>(count));
        } else if (count == 0 || wouldBlock(errno) || errno == ENOBUFS) {
            if (const IoEnd ready = waitFor(socket, POLLOUT, wake, deadline); ready != IoEnd::done)
                return ready;
        } else if (errno == EPIPE || errno == ECONNRESET) {
            return IoEnd::closed;
        } else if (errno != EINTR) {
            return IoEnd::failed;
        }
    }
    return IoEnd::done;
}

} // namespace octet::agent
