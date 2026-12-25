// Descriptors, pipes and sockets that never block without a limit. The client, the server and the process
// runner share it.
#pragma once
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <sys/un.h>
#include <utility>

namespace octet::agent {

/// Owns a file descriptor.
class Descriptor {
public:
    Descriptor() = default;
    explicit Descriptor(int descriptor) : descriptor_(descriptor) {}
    Descriptor(Descriptor&& other) noexcept : descriptor_(std::exchange(other.descriptor_, -1)) {}
    Descriptor& operator=(Descriptor&& other) noexcept {
        if (this != &other) {
            close();
            descriptor_ = std::exchange(other.descriptor_, -1);
        }
        return *this;
    }
    ~Descriptor() { close(); }

    int get() const { return descriptor_; }
    bool isOpen() const { return descriptor_ >= 0; }
    void close();

private:
    int descriptor_ = -1;
};

/// Throws std::system_error with the current errno.
[[noreturn]] void throwError(const char* action);

void setCloseOnExec(int descriptor);
void setNonBlocking(int descriptor);

struct Pipe {
    Descriptor read;
    Descriptor write;
};
/// Both ends close on exec, and both are above the standard descriptors 0 to 2. Throws std::system_error.
Pipe makePipe();

/// Wakes a thread that waits in poll. It stays signalled.
class WakePipe {
public:
    WakePipe(); // throws std::system_error
    void signal() const;
    int descriptor() const { return pipe_.read.get(); }

private:
    Pipe pipe_;
};

using Deadline = std::chrono::steady_clock::time_point;
Deadline after(std::chrono::milliseconds);
/// The timeout for poll, from 0.
int remainingMilliseconds(Deadline);

enum class IoEnd { done, closed, cancelled, timedOut, tooLong, failed };

/// Waits for `events` of poll. Returns `cancelled` as soon as the descriptor `wake` can be read.
IoEnd waitFor(int descriptor, short events, int wake, Deadline);

/// Closes on exec, does not block, and does not send SIGPIPE. Throws std::system_error.
Descriptor makeSocket();
void prepareSocket(int descriptor);
/// Returns an empty text, or the reason why the path cannot be the address of a socket.
std::string makeAddress(const std::string& path, sockaddr_un& address);
/// Returns 0 or the error number.
int connectTo(int socket, const sockaddr_un& address, int wake, Deadline);

/// Reads up to the first line end, which is not part of `line`. `failed` sets errno.
IoEnd readLine(int socket, std::string& line, std::size_t limit, int wake, Deadline);
IoEnd writeAll(int socket, std::string_view text, int wake, Deadline);

} // namespace octet::agent
