#include "plugin/ParameterBank.h"

namespace octet {
namespace {

using Param = SessionController::Param;

Param knobParam(int knob) {
    return static_cast<Param>(static_cast<int>(Param::knob1) + knob);
}

float positionOfPan(double pan) {
    return static_cast<float>((pan + 1.0) * 0.5);
}

const Track* trackInSlot(const Session& session, int slot) {
    for (const auto& track : session.tracks)
        if (track.slot == slot)
            return &track;
    return nullptr;
}

void applyToTrack(SessionController& controller, std::uint64_t id, Param kind, float value) {
    switch (kind) {
    case Param::volume:
        controller.setVolume(id, value);
        break;
    case Param::pan:
        controller.setPan(id, value * 2.0 - 1.0);
        break;
    case Param::mute:
        controller.setMute(id, value >= 0.5f);
        break;
    case Param::solo:
        controller.setSolo(id, value >= 0.5f);
        break;
    default:
        controller.setKnobPosition(id, static_cast<int>(kind) - static_cast<int>(Param::knob1), value, false);
        break;
    }
}

} // namespace

ParameterBank::ParameterBank(juce::AudioProcessor& processor) {
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        const auto number = juce::String(slot + 1);
        auto group =
            std::make_unique<juce::AudioProcessorParameterGroup>("slot" + number, "Track " + number, " ");
        for (std::size_t i = 0; i < kPerSlot; ++i) {
            auto parameter = std::make_unique<TrackParameter>(slot, static_cast<Param>(i));
            slots_[static_cast<std::size_t>(slot)][i] = parameter.get();
            group->addChild(std::move(parameter));
        }
        processor.addParameterGroup(std::move(group));
    }
}

TrackParameter& ParameterBank::at(int slot, Param kind) const {
    return *slots_[static_cast<std::size_t>(slot)][static_cast<std::size_t>(kind)];
}

void ParameterBank::pushTo(Engine& engine) const noexcept {
    const auto used = usedSlots_.load(std::memory_order_relaxed);
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        engine.setVolume(slot, at(slot, Param::volume).getValue());
        engine.setPan(slot, at(slot, Param::pan).getValue() * 2.0f - 1.0f);
        engine.setMute(slot, at(slot, Param::mute).getValue() >= 0.5f);
        // Solo of a slot without a track must not silence the other tracks.
        const bool isUsed = (used >> slot & 1u) != 0;
        engine.setSolo(slot, isUsed && at(slot, Param::solo).getValue() >= 0.5f);
        for (int knob = 0; knob < kKnobCount; ++knob)
            engine.setKnob(slot, knob, at(slot, knobParam(knob)).getValue());
    }
}

void ParameterBank::applyHostChanges(SessionController& controller) {
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        for (auto* parameter : slots_[static_cast<std::size_t>(slot)]) {
            const auto value = parameter->takeHostChange();
            if (!value)
                continue;
            if (const auto* track = trackInSlot(controller.session(), slot))
                applyToTrack(controller, track->id, parameter->kind(), *value);
        }
    }
}

void ParameterBank::followSession(const Session& session) {
    std::uint32_t used = 0;
    for (int slot = 0; slot < kMaxTracks; ++slot) {
        const auto* track = trackInSlot(session, slot);
        const auto* version = track != nullptr ? track->current() : nullptr;
        for (int i = 0; i < kKnobCount; ++i) {
            const auto* knob =
                version != nullptr ? &version->part.knobs[static_cast<std::size_t>(i)] : nullptr;
            auto& parameter = at(slot, knobParam(i));
            if (parameter.describeKnob(knob))
                descriptionChanged_.store(true);
            if (knob != nullptr)
                parameter.followSession(static_cast<float>(knob->toNormalised(knob->value)));
        }
        if (track == nullptr)
            continue;
        used |= 1u << slot;
        at(slot, Param::volume).followSession(static_cast<float>(track->volume));
        at(slot, Param::pan).followSession(positionOfPan(track->pan));
        at(slot, Param::mute).followSession(track->mute ? 1.0f : 0.0f);
        at(slot, Param::solo).followSession(track->solo ? 1.0f : 0.0f);
    }
    usedSlots_.store(used, std::memory_order_relaxed);
}

void ParameterBank::followValue(int slot, Param kind, float value) noexcept {
    at(slot, kind).followSession(kind == Param::pan ? positionOfPan(value) : value);
}

void ParameterBank::notifyHost() {
    for (const auto& slot : slots_)
        for (auto* parameter : slot)
            parameter->notifyHostIfChanged();
}

} // namespace octet
