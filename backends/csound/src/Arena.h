// Memory for one Csound instance during playback.
//
// Csound allocates when a note needs a larger buffer or when more notes sound than before. On the audio
// thread such a call must not reach the system allocator. The arena also limits the memory that generated
// code can use.
#pragma once
#include <array>
#include <cstddef>

namespace octet::csound {

/// Constant time, no lock, no system call after construction. For one thread at a time. In a build with the
/// address sanitizer, the sanitizer finds access outside the blocks.
class Arena {
public:
    /// The reserve is more memory after the capacity. It is not available before openReserve().
    explicit Arena(std::size_t capacity, std::size_t reserve = 0);
    ~Arena();
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    bool valid() const { return base_ != nullptr; }
    bool owns(const void* pointer) const;
    std::size_t used() const { return used_; }
    std::size_t capacity() const { return capacity_; }

    /// Null if the arena is full. The memory is aligned to 64 bytes and is not cleared.
    void* allocate(std::size_t size);
    void release(void* pointer);
    /// The size that the caller asked for.
    static std::size_t sizeOf(void* pointer);

    /// Makes the reserve available. Csound needs some memory to free an instance, also if the arena is full.
    void openReserve() { capacity_ = reservedSize_; }

    /// Touches the next free bytes, so that the first use does not wait for the system.
    void touchAhead(std::size_t size);

private:
    struct Header;
    class HeaderAccess;
    static constexpr std::size_t kClassCount = 128;

    std::byte* base_ = nullptr;
    std::size_t reservedSize_ = 0; // capacity and reserve
    std::size_t capacity_ = 0;
    std::size_t used_ = 0;
    std::array<std::byte*, kClassCount> free_{};
};

} // namespace octet::csound
