// The allow list of the code guard. OpcodeGuide.h has the opcodes that the reference text recommends.
#pragma once
#include <span>
#include <string>
#include <string_view>

namespace octet::csound {

enum class OpcodeFamily {
    oscillator,
    noise,
    envelope,
    control,
    filter,
    effect,
    delay,
    grain,
    physicalModel,
    table,
    math,
    module,       // a complete instrument (F8)
    resonator,    // a complete resonator (F8)
    moduleEffect, // a complete effect (F8)
};

/// The sections of the code that can use an opcode.
enum class CodeSections { both, voice, fx };

/// The permitted range of one opcode argument.
struct ArgumentRange {
    char code;
    double low;
    double high;
};

/// One permitted opcode.
///
/// `arguments` has one letter for each argument. A letter names an entry of argumentRanges(). A dot means
/// that each value is safe. A final star repeats the last letter for all further arguments.
struct OpcodeRule {
    std::string_view name;
    OpcodeFamily family;
    std::string_view arguments;
    std::string_view replacement = {};    // an equal opcode that is safer
    std::string_view fixedArguments = {}; // the guard adds them after the last argument
    CodeSections sections = CodeSections::both;
};

std::span<const OpcodeRule> opcodeRules();
const OpcodeRule* findOpcodeRule(std::string_view name);

/// Null if the argument needs no range.
const ArgumentRange* rangeForArgument(const OpcodeRule& rule, int index);
bool acceptsArgument(const OpcodeRule& rule, int index);

/// True if this Csound build has an opcode with this name.
bool isCsoundOpcode(const std::string& name);

} // namespace octet::csound
