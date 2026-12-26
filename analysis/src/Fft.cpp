#include "fft.h"
#include <cmath>
#include <numbers>
#include <utility>

namespace octet::analysis {

Fft::Fft(std::size_t size) : size_(size), reversed_(size), cosines_(size / 2), sines_(size / 2) {
    for (std::size_t i = 1, bit = size / 2; i < size; ++i)
        reversed_[i] = reversed_[i / 2] / 2 + (i % 2 != 0 ? bit : 0);
    for (std::size_t i = 0; i < size / 2; ++i) {
        const double angle = -2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(size);
        cosines_[i] = std::cos(angle);
        sines_[i] = std::sin(angle);
    }
}

// std::complex is slow here, because its product looks for infinite values.
void Fft::transform(std::vector<double>& real, std::vector<double>& imaginary) const {
    for (std::size_t i = 0; i < size_; ++i)
        if (i < reversed_[i]) {
            std::swap(real[i], real[reversed_[i]]);
            std::swap(imaginary[i], imaginary[reversed_[i]]);
        }
    for (std::size_t half = 1; half < size_; half *= 2) {
        const std::size_t stride = size_ / (2 * half);
        for (std::size_t start = 0; start < size_; start += 2 * half)
            for (std::size_t i = 0; i < half; ++i) {
                const std::size_t a = start + i;
                const std::size_t b = a + half;
                const double c = cosines_[i * stride];
                const double s = sines_[i * stride];
                const double x = real[b] * c - imaginary[b] * s;
                const double y = real[b] * s + imaginary[b] * c;
                real[b] = real[a] - x;
                imaginary[b] = imaginary[a] - y;
                real[a] += x;
                imaginary[a] += y;
            }
    }
}

Spectrum::Spectrum(std::size_t size)
    : fft_(size), window_(size), real_(size), imaginary_(size), magnitudes_(size / 2 + 1) {
    for (std::size_t i = 0; i < size; ++i) {
        const double turn = static_cast<double>(i) / static_cast<double>(size);
        window_[i] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * turn);
    }
}

const std::vector<double>& Spectrum::measure(std::span<const double> frame) {
    for (std::size_t i = 0; i < size(); ++i) {
        real_[i] = frame[i] * window_[i];
        imaginary_[i] = 0.0;
    }
    fft_.transform(real_, imaginary_);
    const double scale = 4.0 / static_cast<double>(size()); // the mean of the window is 0.5
    for (std::size_t i = 0; i < magnitudes_.size(); ++i)
        magnitudes_[i] = scale * std::sqrt(real_[i] * real_[i] + imaginary_[i] * imaginary_[i]);
    return magnitudes_;
}

} // namespace octet::analysis
