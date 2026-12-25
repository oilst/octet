#include "octet/core/Model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace octet {
namespace {

std::string format(const char* pattern, double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, pattern, value);
    return buffer;
}

/// Unlike std::clamp, this gives `low` for NaN: a bad value from a host must not get to the audio engine.
double limit(double value, double low, double high) {
    return std::fmin(std::fmax(value, low), high);
}

} // namespace

bool Knob::isLogarithmic() const {
    return (unit == "Hz" || unit == "s") && min > 0.0 && max / min >= 8.0;
}

double Knob::toNormalised(double nativeValue) const {
    if (!(max > min))
        return 0.0;
    const double v = limit(nativeValue, min, max);
    return isLogarithmic() ? std::log(v / min) / std::log(max / min) : (v - min) / (max - min);
}

double Knob::fromNormalised(double position) const {
    const double x = limit(position, 0.0, 1.0);
    const double v = isLogarithmic() ? min * std::pow(max / min, x) : min + x * (max - min);
    return limit(v, min, max);
}

std::string Knob::displayValue() const {
    if (unit == "%" && max <= 1.5)
        return format("%.0f %%", value * 100.0);
    if (unit == "Hz") {
        if (value >= 1000.0)
            return format("%.1f kHz", value / 1000.0);
        return format(value < 20.0 ? "%.1f Hz" : "%.0f Hz", value);
    }
    if (unit == "s")
        return value < 1.0 ? format("%.0f ms", value * 1000.0) : format("%.2f s", value);
    const double range = max - min;
    const auto text = format(range >= 50.0 ? "%.0f" : range >= 5.0 ? "%.1f" : "%.2f", value);
    return unit.empty() ? text : text + " " + unit;
}

const std::string& codeSection(const TrackCode& code, std::string_view name) {
    static const std::string none;
    const auto found = std::find_if(code.begin(), code.end(), [&](const auto& s) { return s.name == name; });
    return found == code.end() ? none : found->text;
}

std::string_view name(VersionOrigin origin) {
    switch (origin) {
    case VersionOrigin::example:
        return "example";
    case VersionOrigin::imported:
        return "imported";
    case VersionOrigin::generated:
        return "generated";
    case VersionOrigin::repaired:
        return "repaired";
    }
    return "example";
}

const TrackVersion* Track::current() const {
    const bool valid = currentVersion >= 0 && currentVersion < static_cast<int>(versions.size());
    return valid ? &versions[static_cast<std::size_t>(currentVersion)] : nullptr;
}

TrackVersion* Track::current() {
    return const_cast<TrackVersion*>(std::as_const(*this).current());
}

const Track* Session::find(std::uint64_t id) const {
    const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.id == id; });
    return found == tracks.end() ? nullptr : &*found;
}

Track* Session::find(std::uint64_t id) {
    return const_cast<Track*>(std::as_const(*this).find(id));
}

int Session::freeSlot() const {
    for (int slot = 0; slot < kMaxTracks; ++slot)
        if (std::none_of(tracks.begin(), tracks.end(), [&](const Track& t) { return t.slot == slot; }))
            return slot;
    return -1;
}

Session makeNewSession(std::string backendId) {
    Session session;
    session.backendId = std::move(backendId);
    Track track;
    track.id = session.nextTrackId++;
    session.tracks.push_back(std::move(track));
    return session;
}

} // namespace octet
