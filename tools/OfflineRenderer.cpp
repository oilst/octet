#include "OfflineRenderer.h"
#include "octet/core/SessionController.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace octet {
namespace {

/// Memory for the main output and all slots.
class OutputMemory {
public:
    explicit OutputMemory(int maxBlockSize)
        : size_(static_cast<std::size_t>(maxBlockSize)), samples_(size_ * 2 * (kMaxTracks + 1)) {}

    /// All outputs, from `offset` samples after the start of the block.
    OutputBuffers buffers(int offset = 0) {
        const auto pair = [&](std::size_t index) {
            float* start = samples_.data() + 2 * index * size_ + offset;
            return StereoBuffer{start, start + size_};
        };
        OutputBuffers result;
        for (std::size_t slot = 0; slot < result.slots.size(); ++slot)
            result.slots[slot] = pair(slot);
        result.main = pair(result.slots.size());
        return result;
    }

private:
    std::size_t size_;
    std::vector<float> samples_;
};

std::vector<OfflineResult::Problem> findProblems(const SessionController& controller) {
    std::vector<OfflineResult::Problem> problems;
    for (const Track& track : controller.session().tracks) {
        const TrackStatus status = controller.status(track.id);
        if (status.phase != TrackPhase::ready && status.phase != TrackPhase::empty)
            problems.push_back({track.id, status.message});
    }
    return problems;
}

} // namespace

OfflineResult renderOffline(BackendRegistry& registry, const Session& session, const OfflineOptions& options,
                            const BlockSink& sink) {
    const int maxBlockSize = *std::max_element(options.blockSizes.begin(), options.blockSizes.end());
    Engine engine;
    engine.prepare(options.sampleRate, maxBlockSize);
    engine.setOverloadProtection(false); // a slow track must be in the file, not silent
    SessionController controller(registry, engine);
    controller.replaceSession(session);
    controller.prepare({options.sampleRate, maxBlockSize});
    controller.waitUntilIdle();

    OfflineResult result;
    result.session = controller.session();
    const double tempo = result.session.tempo;
    const int bars = options.bars > 0 ? options.bars : result.session.bars;
    const double samplesPerBeat = options.sampleRate * 60.0 / tempo;
    const auto length = static_cast<std::int64_t>(std::llround(bars * kBeatsPerBar * samplesPerBeat));
    const std::int64_t latency = engine.latencySamples();

    OutputMemory memory(maxBlockSize);
    std::chrono::steady_clock::duration engineTime{};
    std::size_t block = 0;
    for (std::int64_t position = 0; position < length + latency; ++block) {
        const int wanted = options.blockSizes[block % options.blockSizes.size()];
        const int count = static_cast<int>(std::min<std::int64_t>(wanted, length + latency - position));
        Transport transport;
        transport.playing = true;
        transport.tempo = tempo;
        transport.beat = static_cast<double>(position) / samplesPerBeat;

        const auto start = std::chrono::steady_clock::now();
        engine.process(transport, memory.buffers(), count);
        engineTime += std::chrono::steady_clock::now() - start;
        controller.update();

        const int skipped = static_cast<int>(std::clamp<std::int64_t>(latency - position, 0, count));
        if (count > skipped)
            sink(memory.buffers(skipped), count - skipped);
        position += count;
    }
    result.problems = findProblems(controller);
    result.audioSeconds = static_cast<double>(length) / options.sampleRate;
    result.engineSeconds = std::chrono::duration<double>(engineTime).count();
    return result;
}

} // namespace octet
