#include "audio/AudioFile.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace octet {
namespace {

constexpr std::size_t kBufferBytes = 65536;

} // namespace

/// Without O_NONBLOCK, the open of a pipe waits for a writer. For a regular file, this flag has no effect.
/// fstat looks at the open file and not at the path, so it is always the same file. The programs that
/// GrooveLM starts do not get the file (O_CLOEXEC).
AudioFile::AudioFile(const std::string& path, const std::atomic<bool>& isCancelled)
    : isCancelled_(isCancelled), handle_(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)) {
    if (!isOpen())
        return;
    if (::fstat(handle_, &start_) == 0 && S_ISREG(start_.st_mode)) {
        buffer_.resize(kBufferBytes);
        return;
    }
    isWrongKind_ = true;
    ::close(handle_);
    handle_ = -1;
}

AudioFile::~AudioFile() {
    if (isOpen())
        ::close(handle_);
}

std::int64_t AudioFile::changeTime() const noexcept {
    return start_.st_mtimespec.tv_sec * std::int64_t{1'000'000'000} + start_.st_mtimespec.tv_nsec;
}

int AudioFile::read(std::int64_t position, void* out, int numBytes) {
    int done = 0;
    while (done < numBytes && position >= 0 && position < size() && !hasStopped()) {
        const bool isBuffered = position >= bufferStart_ && position < bufferStart_ + bufferSize_;
        if (!isBuffered && !fillBuffer(position))
            break;
        const std::int64_t offset = position - bufferStart_;
        const auto count = static_cast<int>(std::min<std::int64_t>(numBytes - done, bufferSize_ - offset));
        std::memcpy(static_cast<char*>(out) + done, buffer_.data() + offset, static_cast<std::size_t>(count));
        done += count;
        position += count;
    }
    return done;
}

bool AudioFile::fillBuffer(std::int64_t position) {
    ssize_t count = 0;
    do {
        count = ::pread(handle_, buffer_.data(), buffer_.size(), position);
    } while (count < 0 && errno == EINTR && !isCancelled_);
    bufferStart_ = position;
    bufferSize_ = std::max<ssize_t>(count, 0);
    hasFailed_ = count <= 0; // 0: the file is shorter now
    return !hasFailed_;
}

bool AudioFile::isIntact() const {
    struct stat now {};
    return !hasFailed_ && isOpen() && ::fstat(handle_, &now) == 0 && now.st_size == start_.st_size &&
           now.st_mtimespec.tv_sec == start_.st_mtimespec.tv_sec &&
           now.st_mtimespec.tv_nsec == start_.st_mtimespec.tv_nsec;
}

} // namespace octet
