// The offline check of a part (B4, K7) and the measurement of its processor load.
#pragma once
#include "octet/core/Backend.h"

namespace octet::csound {

/// A part that needs a gain above kMaxPartGain does not pass the check.
CheckResult checkPart(const CheckRequest& request);

/// Processor time divided by audio time.
struct CpuLoad {
    double average = 0.0;
    double peak = 0.0; // see LoadResult::peakLoad
};

/// Plays the two bars of the part with the most sound. It stops early if the load is above the limit of the
/// check. The instrument is not in its start state after it.
CpuLoad measureCpuLoad(Instrument& instrument, const Part& part, double tempo, double sampleRate);

} // namespace octet::csound
