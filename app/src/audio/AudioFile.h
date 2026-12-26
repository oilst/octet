// The bytes of an audio file of the user (F5). The file can be on a slow volume, and it can change or go away
// during the read. Each read then ends, and isIntact() tells the problem.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace octet {

class AudioFile {
public:
    /// Opens only a regular file. A folder, a pipe and a device never block the thread. If `isCancelled`
    /// becomes true, the file has no more data, so a decoder that looks through the full file also ends.
    AudioFile(const std::string& path, const std::atomic<bool>& isCancelled);
    ~AudioFile();
    AudioFile(const AudioFile&) = delete;
    AudioFile& operator=(const AudioFile&) = delete;

    bool isOpen() const noexcept { return handle_ >= 0; }
    /// The path exists, but it is not a file with data.
    bool isWrongKind() const noexcept { return isWrongKind_; }
    std::int64_t size() const noexcept { return start_.st_size; }
    /// Nanoseconds since 1970, of the last change of the data.
    std::int64_t changeTime() const noexcept;
    /// Copies the bytes from this position, and returns their number. It is smaller only at the end of the
    /// file, after a problem and after a cancel.
    int read(std::int64_t position, void* out, int numBytes);
    /// No more data comes, because of a problem or a cancel.
    bool hasStopped() const noexcept { return hasFailed_ || isCancelled_; }
    /// False if the disk gave an error, or if a different program changed the file since the constructor.
    bool isIntact() const;

private:
    bool fillBuffer(std::int64_t position);

    const std::atomic<bool>& isCancelled_;
    int handle_ = -1;
    bool isWrongKind_ = false;
    bool hasFailed_ = false;
    struct stat start_ {}; // at the constructor
    std::vector<char> buffer_; // the decoders read some bytes at a time
    std::int64_t bufferStart_ = 0;
    std::int64_t bufferSize_ = 0;
};

} // namespace octet
