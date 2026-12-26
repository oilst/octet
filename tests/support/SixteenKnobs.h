// A list of 16 knobs for the tests of the knob pages (F7).
#pragma once
#include "octet/core/Model.h"
#include <cstddef>
#include <optional>

namespace octet::test {

/// Each knob has its own label and range. No knob has a lock.
inline KnobList makeSixteenKnobs() {
    return {{"Wave", 0.0, 1.0, 0.3, 0.35, "%"},       {"Detune", 0.0, 0.5, 0.1, 0.2, ""},
            {"Sub", 0.0, 1.0, 0.4, 0.4, "%"},         {"Growl", 0.0, 8.0, 1.0, 2.0, "x"},
            {"Attack", 0.001, 0.5, 0.01, 0.02, "s"},  {"Decay", 0.03, 2.0, 0.3, 0.25, "s"},
            {"Sustain", 0.0, 1.0, 0.6, 0.7, "%"},     {"Release", 0.01, 3.0, 0.2, 0.3, "s"},
            {"Drive", 0.0, 1.0, 0.2, 0.5, "%"},       {"Chorus", 0.0, 0.9, 0.2, 0.1, "%"},
            {"Echo", 0.0, 0.7, 0.15, 0.3, "%"},       {"Room", 0.0, 0.6, 0.1, 0.2, "%"},
            {"Cutoff", 80.0, 5000.0, 600.0, 900.0, "Hz"}, {"Reso", 0.0, 0.95, 0.3, 0.4, "%"},
            {"Env", -1.0, 1.0, 0.5, 0.25, ""},        {"Velocity", 0.0, 2.0, 0.4, 1.5, "x"}};
}

/// The step has a value for one knob and no other setting.
inline StepSettings makeStepValue(int step, std::size_t knob, double value) {
    StepSettings settings;
    settings.step = step;
    settings.values[knob] = value;
    return settings;
}

} // namespace octet::test
