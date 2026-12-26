// The random numbers of the sound modules (F8).
#pragma once
#include <cstdint>

namespace octet::csound {

/// While this object exists, the originals on this thread take their random numbers from the given state.
/// Without it, two tracks would change one common state (H3).
class RandomScope {
public:
    explicit RandomScope(std::uint32_t& state);
    ~RandomScope();
    RandomScope(const RandomScope&) = delete;
    RandomScope& operator=(const RandomScope&) = delete;
};

} // namespace octet::csound
