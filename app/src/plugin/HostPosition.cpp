#include "plugin/HostPosition.h"

namespace octet {
namespace {

using Position = juce::AudioPlayHead::PositionInfo;

/// Some hosts give only a tempo and a time. The result is exact while the tempo is constant.
double beatFromTime(const Position& position, double sampleRate, double tempo) noexcept {
    if (const auto samples = position.getTimeInSamples())
        return static_cast<double>(*samples) * tempo / (60.0 * sampleRate);
    return position.getTimeInSeconds().orFallback(0.0) * tempo / 60.0;
}

void readLoop(const Position& position, Transport& transport) noexcept {
    const auto loop = position.getLoopPoints();
    if (!position.getIsLooping() || !loop || loop->ppqEnd <= loop->ppqStart)
        return;
    transport.looping = true;
    transport.loopStartBeat = loop->ppqStart;
    transport.loopEndBeat = loop->ppqEnd;
}

} // namespace

std::optional<HostPosition> readHostPosition(juce::AudioPlayHead* playHead, double sampleRate,
                                             double replacementTempo) noexcept {
    if (playHead == nullptr)
        return std::nullopt;
    const auto position = playHead->getPosition();
    if (!position)
        return std::nullopt;

    const auto beat = position->getPpqPosition();
    const double hostTempo = position->getBpm().orFallback(0.0);
    if (!beat && hostTempo <= 0.0)
        return std::nullopt;

    HostPosition result;
    result.hasTempo = hostTempo > 0.0;
    Transport& transport = result.transport;
    transport.playing = position->getIsPlaying() || position->getIsRecording();
    transport.tempo = result.hasTempo ? hostTempo : replacementTempo;
    transport.beat = beat ? *beat : beatFromTime(*position, sampleRate, transport.tempo);
    readLoop(*position, transport);
    return result;
}

} // namespace octet
