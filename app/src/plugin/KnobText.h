// Reads the value that a user types for a knob (requirement U7).
#pragma once
#include "octet/core/Model.h"
#include <optional>
#include <string_view>

namespace octet {

/// The first number in the text, with a point or a comma as the decimal sign.
std::optional<double> parseNumber(std::string_view text);

/// Reads a value such as "1.2 kHz", "160 ms", "45 %" or "0.7" and gives the knob position from 0 to 1.
/// A number without a unit uses the unit that fits the range of the knob.
std::optional<double> parseKnobPosition(const Knob&, std::string_view text);

/// The text for a knob position, in the unit of the knob.
std::string knobTextAt(Knob, double position);

} // namespace octet
