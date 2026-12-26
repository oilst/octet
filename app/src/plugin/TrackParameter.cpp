#include "plugin/TrackParameter.h"
#include "plugin/KnobText.h"
#include <cmath>

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr float kSameValue = 1.0e-5f; // a knob position changes a little on its way through the native unit

/// The number that the host and the code use for the knob, from 1.
int knobNumber(Param kind) {
    return static_cast<int>(kind) - static_cast<int>(Param::knob1) + 1;
}

juce::String idSuffix(Param kind) {
    static constexpr const char* names[] = {"volume", "pan", "mute", "solo"};
    return kind < Param::knob1 ? juce::String(names[static_cast<int>(kind)])
                               : "knob" + juce::String(knobNumber(kind));
}

juce::String fixedName(Param kind) {
    static constexpr const char* names[] = {"Volume", "Pan", "Mute", "Solo"};
    return kind < Param::knob1 ? juce::String(names[static_cast<int>(kind)])
                               : "Knob " + juce::String(knobNumber(kind));
}

juce::String makeId(int slot, Param kind) {
    return "s" + juce::String(slot + 1).paddedLeft('0', 2) + "." + idSuffix(kind);
}

/// K5: each new set of parameters gets the next number. An Audio Unit sorts its list by this number first,
/// so the older parameters keep their places.
int versionHint(Param kind) {
    return kind < Param::knob5 ? 1 : 2;
}

juce::String withTrackNumber(int slot, const juce::String& name) {
    return "T" + juce::String(slot + 1) + " " + name;
}

float defaultFor(Param kind) {
    switch (kind) {
    case Param::volume:
        return 0.8f;
    case Param::mute:
    case Param::solo:
        return 0.0f;
    default:
        return 0.5f;
    }
}

juce::String panText(float value) {
    const int amount = juce::roundToInt((value * 2.0f - 1.0f) * 100.0f);
    if (amount == 0)
        return "Centre";
    return juce::String(std::abs(amount)) + (amount < 0 ? " left" : " right");
}

float panFromText(const juce::String& text) {
    const double amount = parseNumber(text.toStdString()).value_or(0.0) / 100.0;
    const bool left = text.trimEnd().toLowerCase().endsWithChar('l') || text.containsIgnoreCase("left");
    return static_cast<float>(0.5 + 0.5 * (left ? -std::abs(amount) : amount));
}

} // namespace

TrackParameter::TrackParameter(int slot, Param kind)
    : AudioProcessorParameterWithID(juce::ParameterID(makeId(slot, kind), versionHint(kind)),
                                    withTrackNumber(slot, fixedName(kind))),
      slot_(slot), kind_(kind), state_(stateOf(defaultFor(kind))), default_(defaultFor(kind)) {}

void TrackParameter::setValue(float newValue) {
    if (heldByUser_.load(std::memory_order_acquire))
        return;
    const float limited = juce::jlimit(0.0f, 1.0f, newValue);
    const float value = isSwitch() ? (limited >= 0.5f ? 1.0f : 0.0f) : limited;
    // A host can send the same value back. That is not a change, so it must not get the mark.
    auto seen = state_.load(std::memory_order_acquire);
    while (valueOf(seen) != value &&
           !state_.compare_exchange_weak(seen, stateOf(value) | kHostMark, std::memory_order_acq_rel)) {
    }
}

juce::String TrackParameter::getName(int maximumLength) const {
    const juce::ScopedLock lock(knobLock_);
    const auto shown =
        hostName_.empty() ? name : withTrackNumber(slot_, juce::String::fromUTF8(hostName_.c_str()));
    return shown.substring(0, maximumLength);
}

juce::String TrackParameter::getText(float normalisedValue, int maximumLength) const {
    const auto text = [&]() -> juce::String {
        if (isSwitch())
            return normalisedValue >= 0.5f ? "On" : "Off";
        if (kind_ == Param::pan)
            return panText(normalisedValue);
        const juce::ScopedLock lock(knobLock_);
        if (knob_)
            return juce::String::fromUTF8(knobTextAt(*knob_, normalisedValue).c_str());
        return juce::String(juce::roundToInt(normalisedValue * 100.0f)) + " %";
    }();
    return maximumLength > 0 ? text.substring(0, maximumLength) : text;
}

float TrackParameter::getValueForText(const juce::String& text) const {
    const auto clean = text.toStdString();
    if (isSwitch())
        return text.trim().equalsIgnoreCase("on") || parseNumber(clean).value_or(0.0) >= 0.5 ? 1.0f : 0.0f;
    if (kind_ == Param::pan)
        return juce::jlimit(0.0f, 1.0f, panFromText(text));
    const juce::ScopedLock lock(knobLock_);
    if (knob_)
        return static_cast<float>(parseKnobPosition(*knob_, clean).value_or(getValue()));
    return juce::jlimit(0.0f, 1.0f, static_cast<float>(parseNumber(clean).value_or(0.0) / 100.0));
}

int TrackParameter::getNumSteps() const {
    return isSwitch() ? 2 : AudioProcessorParameterWithID::getNumSteps();
}

std::optional<float> TrackParameter::takeHostChange() noexcept {
    const auto seen = state_.fetch_and(~kHostMark, std::memory_order_acq_rel);
    return isFromHost(seen) ? std::optional(valueOf(seen)) : std::nullopt;
}

void TrackParameter::followSession(float value) noexcept {
    auto seen = state_.load(std::memory_order_acquire);
    if (isFromHost(seen) || std::abs(valueOf(seen) - value) <= kSameValue)
        return;
    // If the host writes a value at this moment, the exchange fails and the value of the host stays.
    if (state_.compare_exchange_strong(seen, stateOf(value), std::memory_order_acq_rel))
        mustNotify_.store(true, std::memory_order_release);
}

bool TrackParameter::describeKnob(const Knob* knob, const std::string& hostName) {
    if (!isKnob())
        return false;
    const juce::ScopedLock lock(knobLock_);
    if (knob == nullptr) {
        const bool changed = knob_.has_value();
        knob_.reset();
        hostName_.clear();
        default_.store(defaultFor(kind_), std::memory_order_relaxed);
        return changed;
    }
    const bool same = knob_ && hostName_ == hostName && knob_->unit == knob->unit &&
                      knob_->min == knob->min && knob_->max == knob->max && knob_->def == knob->def;
    if (same)
        return false;
    knob_ = *knob;
    hostName_ = hostName;
    default_.store(static_cast<float>(knob->toNormalised(knob->def)), std::memory_order_relaxed);
    return true;
}

void TrackParameter::notifyHostIfChanged() {
    if (mustNotify_.exchange(false, std::memory_order_acquire))
        sendValueChangedMessageToListeners(getValue());
}

void TrackParameter::beginUserGesture() {
    heldByUser_.store(true, std::memory_order_release);
    beginChangeGesture();
}

void TrackParameter::endUserGesture() {
    endChangeGesture();
    heldByUser_.store(false, std::memory_order_release);
}

} // namespace octet
