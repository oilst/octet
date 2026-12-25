#include "RateConverter.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace octet::csound {
namespace {

constexpr double kZeroCrossings = 16.0;
// The end of the pass band. The filter needs the space up to half of the lower rate for its slope.
constexpr double kPassBand = 0.93;
// Rates without a large common divisor would need a very large table. The error of this many rows is not
// audible.
constexpr int kMaxRows = 1024;

/// A sinc with a Blackman window. The distance is in samples of the lower rate.
double kernel(double distance) {
    if (std::abs(distance) >= kZeroCrossings)
        return 0.0;
    const double x = std::numbers::pi * distance * kPassBand;
    const double sinc = std::abs(x) < 1.0e-9 ? 1.0 : std::sin(x) / x;
    const double window = std::numbers::pi * distance / kZeroCrossings;
    return sinc * (0.42 + 0.5 * std::cos(window) + 0.08 * std::cos(2.0 * window));
}

} // namespace

RateTable::RateTable(int inputRate, int outputRate)
    : inputRate_(inputRate / std::gcd(inputRate, outputRate)),
      outputRate_(outputRate / std::gcd(inputRate, outputRate)) {
    if (inputRate_ == outputRate_)
        return;
    const double scale = std::min(1.0, static_cast<double>(outputRate_) / inputRate_);
    reach_ = std::min(kMaxReach, static_cast<int>(std::ceil(kZeroCrossings / scale)));
    rows_ = std::min(outputRate_, kMaxRows);
    weights_.reserve(static_cast<std::size_t>(rows_) * static_cast<std::size_t>(length()));
    for (int row = 0; row < rows_; ++row) {
        double sum = 0.0;
        for (int i = 0; i < length(); ++i)
            sum += kernel((i - reach_ - static_cast<double>(row) / rows_) * scale);
        for (int i = 0; i < length(); ++i)
            weights_.push_back(
                static_cast<float>(kernel((i - reach_ - static_cast<double>(row) / rows_) * scale) / sum));
    }
}

const float* RateTable::weights(int phase) const {
    const auto row = static_cast<std::size_t>(static_cast<long long>(phase) * rows_ / outputRate_);
    return weights_.data() + row * static_cast<std::size_t>(length());
}

void RateConverter::start(const RateTable& table) {
    table_ = &table;
    phase_ = 0;
    missing_ = table.reach() + 1;
    next_ = 0;
    samples_.fill(0.0F);
}

void RateConverter::push(float sample) {
    samples_[next_] = sample;
    samples_[next_ + kSize] = sample;
    next_ = (next_ + 1) % kSize;
    --missing_;
}

float RateConverter::take() {
    float result = 0.0F;
    if (table_->reach() == 0) {
        result = samples_[next_ + kSize - 1];
    } else {
        const auto length = static_cast<std::size_t>(table_->length());
        const float* first = samples_.data() + next_ + kSize - length;
        const float* weights = table_->weights(phase_);
        for (std::size_t i = 0; i < length; ++i)
            result += first[i] * weights[i];
    }
    phase_ += table_->inputRate();
    missing_ += phase_ / table_->outputRate();
    phase_ %= table_->outputRate();
    return result;
}

} // namespace octet::csound
