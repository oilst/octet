#include "Arena.h"
#include <algorithm>
#include <bit>
#include <new>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define OCTET_ADDRESS_SANITIZER 1
#endif
#endif
#ifdef OCTET_ADDRESS_SANITIZER
#include <sanitizer/asan_interface.h>
#else
#define ASAN_POISON_MEMORY_REGION(address, size) ((void)(address), (void)(size))
#define ASAN_UNPOISON_MEMORY_REGION(address, size) ((void)(address), (void)(size))
#endif

namespace octet::csound {
namespace {

constexpr std::size_t kHeaderSize = 64; // keeps the data on a cache line
constexpr std::size_t kSmallest = 64;
constexpr std::size_t kPageSize = 4096;

struct SizeClass {
    std::size_t index;
    std::size_t size;
};

/// Four classes for each power of two. This wastes at most a fifth of a block.
SizeClass classFor(std::size_t size) {
    const std::size_t rounded = std::max(size, kSmallest);
    const int power = std::bit_width(rounded - 1) - 1; // 2^power < rounded <= 2^(power + 1)
    const std::size_t base = std::size_t{1} << power;
    const std::size_t step = base / 4;
    const std::size_t steps = (rounded - base + step - 1) / step;
    return {static_cast<std::size_t>(power - 5) * 4 + steps, base + steps * step};
}

std::byte* takeFromSystem(std::size_t capacity) {
#ifdef _WIN32
    return static_cast<std::byte*>(VirtualAlloc(nullptr, capacity, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
    void* memory =
        mmap(nullptr, capacity, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    return memory == MAP_FAILED ? nullptr : static_cast<std::byte*>(memory);
#endif
}

void giveBack(std::byte* memory, [[maybe_unused]] std::size_t capacity) {
#ifdef _WIN32
    VirtualFree(memory, 0, MEM_RELEASE);
#else
    munmap(memory, capacity);
#endif
}

} // namespace

struct Arena::Header {
    std::byte* next;
    std::size_t requestedSize;
    std::size_t classIndex;
};

/// Opens the header for the sanitizer during a call of the arena.
class Arena::HeaderAccess {
public:
    explicit HeaderAccess(void* header) : header_(header) {
        ASAN_UNPOISON_MEMORY_REGION(header_, kHeaderSize);
    }
    ~HeaderAccess() { ASAN_POISON_MEMORY_REGION(header_, kHeaderSize); }
    HeaderAccess(const HeaderAccess&) = delete;
    HeaderAccess& operator=(const HeaderAccess&) = delete;
    Header* get() const { return static_cast<Header*>(header_); }
    Header* operator->() const { return get(); }

private:
    void* header_;
};

Arena::Arena(std::size_t capacity, std::size_t reserve)
    : base_(takeFromSystem(capacity + reserve)), reservedSize_(base_ != nullptr ? capacity + reserve : 0),
      capacity_(base_ != nullptr ? capacity : 0) {
    static_assert(sizeof(Header) <= kHeaderSize);
    ASAN_POISON_MEMORY_REGION(base_, reservedSize_);
}

Arena::~Arena() {
    ASAN_UNPOISON_MEMORY_REGION(base_, reservedSize_);
    if (base_ != nullptr)
        giveBack(base_, reservedSize_);
}

bool Arena::owns(const void* pointer) const {
    const auto* address = static_cast<const std::byte*>(pointer);
    return address >= base_ && address < base_ + reservedSize_;
}

void* Arena::allocate(std::size_t size) {
    if (size > capacity_)
        return nullptr;
    const SizeClass sizeClass = classFor(size);
    std::byte* block = free_[sizeClass.index];
    if (block != nullptr) {
        free_[sizeClass.index] = HeaderAccess(block)->next;
    } else {
        const std::size_t wanted = kHeaderSize + sizeClass.size;
        const std::size_t total = (wanted + kHeaderSize - 1) / kHeaderSize * kHeaderSize;
        if (total > capacity_ - used_)
            return nullptr;
        block = base_ + used_;
        used_ += total;
    }
    const HeaderAccess header(block);
    *header.get() = Header{nullptr, size, sizeClass.index};
    ASAN_UNPOISON_MEMORY_REGION(block + kHeaderSize, size);
    return block + kHeaderSize;
}

void Arena::release(void* pointer) {
    std::byte* block = static_cast<std::byte*>(pointer) - kHeaderSize;
    const HeaderAccess header(block);
    ASAN_POISON_MEMORY_REGION(pointer, header->requestedSize);
    header->next = free_[header->classIndex];
    free_[header->classIndex] = block;
}

std::size_t Arena::sizeOf(void* pointer) {
    return HeaderAccess(static_cast<std::byte*>(pointer) - kHeaderSize)->requestedSize;
}

void Arena::touchAhead(std::size_t size) {
    const std::size_t count = std::min(capacity_ - used_, size);
    ASAN_UNPOISON_MEMORY_REGION(base_ + used_, count);
    for (std::size_t i = 0; i < count; i += kPageSize)
        *static_cast<volatile std::byte*>(base_ + used_ + i) = std::byte{0};
    ASAN_POISON_MEMORY_REGION(base_ + used_, count);
}

} // namespace octet::csound
