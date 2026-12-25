// The building blocks that the reference text recommends to the model (B2). The code guard also permits other
// opcodes: these are aliases, or a model often uses them in a wrong way.
#pragma once
#include "OpcodeTable.h"
#include <span>
#include <string_view>

namespace octet::csound {

/// How to use one opcode. A test compiles each entry with Csound.
struct OpcodeUsage {
    std::string_view name;
    OpcodeFamily family;
    /// The arguments in order. The first letter of a name is the highest rate that the opcode accepts there:
    /// a, k or i. The letter x means all rates. Brackets contain optional arguments. Numbers are fixed.
    std::string_view arguments;
    std::string_view note = {};    // units, ranges and faults that a model cannot know
    std::string_view outputs = {}; // empty for one audio output
};

std::span<const OpcodeUsage> opcodeUsages();

} // namespace octet::csound
