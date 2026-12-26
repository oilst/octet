// A fast Fourier transform, and the spectrum of a frame.
#pragma once
#include <cstddef>
#include <span>
#include <vector>

namespace octet::analysis {

/// For one size, a power of 2.
class Fft {
public:
    explicit Fft(std::size_t size);
    std::size_t size() const { return size_; }
    /// Replaces the data with its transform. Both lists have size() values.
    void transform(std::vector<double>& real, std::vector<double>& imaginary) const;

private:
    std::size_t size_;
    std::vector<std::size_t> reversed_;
    std::vector<double> cosines_, sines_; // of one half turn
};

/// The magnitudes of a frame with a Hann window. A full sine has the magnitude 1.
class Spectrum {
public:
    explicit Spectrum(std::size_t size);
    std::size_t size() const { return fft_.size(); }
    /// The result has size() / 2 + 1 values, and stays correct until the next call.
    const std::vector<double>& measure(std::span<const double> frame);

private:
    Fft fft_;
    std::vector<double> window_, real_, imaginary_, magnitudes_;
};

} // namespace octet::analysis
