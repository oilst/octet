// The small signal parts of the engine: ramps, pan, limiter and the denormal setting of the processor.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace octet {

/// Sets denormal numbers to zero while it exists. Tails that become very small then cost no extra time.
class DenormalGuard {
public:
    DenormalGuard() noexcept : saved_(read()) { write(saved_ | kFlushBits); }
    ~DenormalGuard() { write(saved_); }
    DenormalGuard(const DenormalGuard&) = delete;
    DenormalGuard& operator=(const DenormalGuard&) = delete;

private:
#if defined(__aarch64__)
    static constexpr std::uint64_t kFlushBits = std::uint64_t{1} << 24; // FZ
    static std::uint64_t read() noexcept {
        std::uint64_t value = 0;
        asm volatile("mrs %0, fpcr" : "=r"(value));
        return value;
    }
    static void write(std::uint64_t value) noexcept { asm volatile("msr fpcr, %0" : : "r"(value)); }
#elif defined(__x86_64__) || defined(_M_X64)
    static constexpr std::uint64_t kFlushBits = 0x8040; // FTZ and DAZ
    static std::uint64_t read() noexcept { return _mm_getcsr(); }
    static void write(std::uint64_t value) noexcept { _mm_setcsr(static_cast<unsigned>(value)); }
#else
    static constexpr std::uint64_t kFlushBits = 0;
    static std::uint64_t read() noexcept { return 0; }
    static void write(std::uint64_t) noexcept {}
#endif
    std::uint64_t saved_;
};

/// A gain that moves to its target on a straight line. The value depends only on the number of samples since
/// the target changed, thus not on the block size.
class Ramp {
public:
    void jumpTo(float value) noexcept {
        target_ = value;
        remaining_ = 0;
    }
    void moveTo(float target, int samples) noexcept {
        if (samples <= 0)
            return jumpTo(target);
        if (target == target_)
            return;
        step_ = (target - at(0)) / static_cast<float>(samples);
        target_ = target;
        remaining_ = samples;
    }
    float at(int sample) const noexcept {
        return sample < remaining_ ? target_ - step_ * static_cast<float>(remaining_ - sample) : target_;
    }
    int remaining() const noexcept { return remaining_; }
    void skip(int samples) noexcept { remaining_ -= std::min(samples, remaining_); }

    /// Multiplies the buffer by the gain. Does not move the ramp: call skip() after all channels.
    void apply(float* buffer, int samples) const noexcept {
        const int moving = std::min(samples, remaining_);
        for (int i = 0; i < moving; ++i)
            buffer[i] *= target_ - step_ * static_cast<float>(remaining_ - i);
        for (int i = moving; i < samples; ++i)
            buffer[i] *= target_;
    }

private:
    float target_ = 0.0f;
    float step_ = 0.0f;
    int remaining_ = 0;
};

struct PanGains {
    float left = 1.0f;
    float right = 1.0f;
};

/// Equal-power pan with 0 dB at the centre: at the centre both gains are 1, at an end one gain is 0 and the
/// other is the square root of 2 (+3 dB). left^2 + right^2 is always 2.
inline PanGains panGains(float pan) noexcept {
    constexpr double kQuarterPi = 0.78539816339744830962;
    constexpr double kRootTwo = 1.41421356237309504880;
    if (pan <= -1.0f)
        return {static_cast<float>(kRootTwo), 0.0f};
    if (pan >= 1.0f)
        return {0.0f, static_cast<float>(kRootTwo)};
    const double angle = (static_cast<double>(pan) + 1.0) * kQuarterPi;
    return {static_cast<float>(kRootTwo * std::cos(angle)), static_cast<float>(kRootTwo * std::sin(angle))};
}

/// Peak limiter for a slot or the main output: instant attack, 150 ms release, the same gain for both
/// channels.
class Limiter {
public:
    static constexpr double kReleaseSeconds = 0.15;

    explicit Limiter(float ceiling) noexcept : ceiling_(ceiling) {}
    void reset() noexcept { envelope_ = 0.0f; }
    void prepare(double sampleRate) noexcept {
        reset();
        release_ = static_cast<float>(std::exp(-1.0 / (kReleaseSeconds * sampleRate)));
    }
    void process(float* left, float* right, int samples) noexcept {
        for (int i = 0; i < samples; ++i) {
            const float peak = std::max(std::abs(left[i]), std::abs(right[i]));
            envelope_ = std::max(peak, envelope_ * release_);
            if (envelope_ <= ceiling_)
                continue;
            const float gain = ceiling_ / envelope_;
            left[i] = std::clamp(left[i] * gain, -ceiling_, ceiling_);
            right[i] = std::clamp(right[i] * gain, -ceiling_, ceiling_);
        }
    }

private:
    float ceiling_;
    float envelope_ = 0.0f;
    float release_ = 0.0f;
};

/// Makes the output of generated code safe: NaN and infinity become 0, and the sum of voices cannot overflow.
inline void removeInvalidSamples(float* buffer, int samples) noexcept {
    constexpr float kMaxFloat = std::numeric_limits<float>::max();
    constexpr float kRunaway = 1e6f;
    for (int i = 0; i < samples; ++i) {
        const float x = buffer[i];
        buffer[i] = std::abs(x) <= kMaxFloat ? std::clamp(x, -kRunaway, kRunaway) : 0.0f;
    }
}

} // namespace octet
