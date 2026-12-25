// Renders a session faster than real time through the same engine as the plugin (requirements B7, H3).
#pragma once
#include "octet/core/Engine.h"
#include "octet/core/Model.h"
#include <functional>
#include <string>
#include <vector>

namespace octet {

struct OfflineOptions {
    double sampleRate = 48000.0;
    int bars = 0;                     // 0: the global length of the session
    std::vector<int> blockSizes{512}; // used in turn; each from 1
};

/// Audio of one block. The slots have the sound of each track after its fader.
using BlockSink = std::function<void(const OutputBuffers&, int numSamples)>;

struct OfflineResult {
    struct Problem {
        std::uint64_t trackId = 0;
        std::string message;
    };
    std::vector<Problem> problems; // tracks that have a version but no sound
    Session session;               // after the repair by the controller
    double audioSeconds = 0.0;
    double engineSeconds = 0.0; // time in Engine::process
};

/// Plays the session from its start. The output has no latency: the constant delay of the engine is removed.
OfflineResult renderOffline(BackendRegistry&, const Session&, const OfflineOptions&, const BlockSink&);

} // namespace octet
