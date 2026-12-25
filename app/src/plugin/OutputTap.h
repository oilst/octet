// A listener for the main output of the processor. The recorder of the standalone app is one (requirement
// A4). In a plugin there is none.
#pragma once
#include "octet/core/Engine.h"

namespace octet {

class OutputTap {
public:
    virtual ~OutputTap() = default;
    /// Audio thread, after the engine. It must not allocate, lock or use files (H7). `start` is the transport
    /// of the first sample.
    virtual void takeOutput(const Transport& start, StereoBuffer main, int numSamples) noexcept = 0;
    /// The audio stops or its settings change. Never at the same time as takeOutput.
    virtual void audioInterrupted() noexcept = 0;
};

} // namespace octet
