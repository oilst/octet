// The sound modules (F8) run at their own sample rate, because their filters and tables are made for it.
// These classes convert audio between this rate and the rate of the instrument.
#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace octet::csound {

/// The filter for one pair of sample rates. The load makes it, and all voices share it.
class RateTable {
public:
    /// The lowest and the highest rate of an instrument differ by less than this factor from a module.
    static constexpr int kMaxReach = 160;

    RateTable(int inputRate, int outputRate);

    int inputRate() const { return inputRate_; }
    int outputRate() const { return outputRate_; }
    /// The number of input samples on each side of an output sample. 0 for equal rates.
    int reach() const { return reach_; }
    int length() const { return 2 * reach_ + 1; }
    /// The weights for the position phase / outputRate after an input sample.
    const float* weights(int phase) const;

private:
    int inputRate_; // both without their common divisor
    int outputRate_;
    int reach_ = 0;
    int rows_ = 1;
    std::vector<float> weights_;
};

/// The state of one channel. The positions are whole numbers, so the output never drifts.
///
/// push() gives an input sample, and take() gives an output sample. The caller asks needsInput() before each
/// take(). The first output sample has the same time as the first input sample.
class RateConverter {
public:
    void start(const RateTable& table);

    bool needsInput() const { return missing_ > 0; }
    void push(float sample);
    float take();

private:
    static constexpr std::size_t kSize = 512; // a power of two, longer than the longest filter
    static_assert(kSize > 2 * RateTable::kMaxReach + 1);

    const RateTable* table_ = nullptr;
    int phase_ = 0;
    int missing_ = 0;
    std::size_t next_ = 0;
    std::array<float, 2 * kSize> samples_{}; // each sample two times, so that a range never wraps
};

} // namespace octet::csound
