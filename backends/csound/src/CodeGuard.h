// The guard for generated code (Q6, B9). Generated code is hostile until the guard accepts it.
//
// The guard reads the code with its own parser. It accepts only assignments, if blocks and opcodes from an
// allow list. Then it writes new code from the parsed statements. Csound never sees the original text, so a
// difference between the two parsers cannot let code through.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace octet::csound {

enum class CodeRole { voice, fx };

/// The function tables of both code sections. The arguments are constants, so the tables are made one time
/// before the first note. The playback then makes no table.
class TableList {
public:
    /// Returns the table number, or 0 if there are too many tables.
    int add(const std::string& arguments);
    /// Header statements that make the tables.
    std::string definitions() const;

private:
    std::vector<std::string> arguments_;
};

struct GuardResult {
    std::string code;  // safe code with the line numbers of the original text
    std::string error; // empty if the code is accepted, else a message that names the token and the line
    /// For each module that plays a chord: the chord number, or nothing if the code calculates it (F8).
    std::vector<std::optional<int>> chords = {};

    bool ok() const { return error.empty(); }
};

GuardResult guardCode(std::string_view text, CodeRole role, TableList& tables);

/// The opcodes that keep an argument in its safe range. The host registers them.
inline constexpr const char* kLimitOpcode = "octlimit";
inline constexpr const char* kDensityOpcode = "octdensity"; // also makes changes smooth

} // namespace octet::csound
