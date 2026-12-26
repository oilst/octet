// The text around the generated code, and the error text of Csound.
#include "CsoundInstrument.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace octet::csound {
namespace {

/// For example "iK1, iK2, iK3, iK4, iBeat octknobsi" and the same with k. See registerHostOpcodes().
std::string knobVariables(const KnobList& knobs) {
    std::string text;
    for (const std::string rate : {"i", "k"}) {
        for (std::size_t number = 1; number <= knobs.size(); ++number)
            text += rate + "K" + std::to_string(number) + ", ";
        text += rate + "Beat octknobs" + rate + (knobs.hasPages() ? "16" : "") + "\n";
    }
    return text;
}

int countLines(const std::string& text) {
    return static_cast<int>(std::ranges::count(text, '\n'));
}

bool isErrorLine(const std::string& line) {
    std::string lower = line;
    std::ranges::transform(lower, lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto has = [&lower](std::string_view word) { return lower.find(word) != std::string::npos; };
    if (has("deprecated") || has("errors in performance") || has("note deleted") || has("event aborted") ||
        has("parser failure") || has("parsing failed") || has("could not be determined"))
        return false;
    return has("error") || has("unable to") || has("not allowed") || has("failed") || has("invalid") ||
           has("undefined") || has("before defined") || has("failure");
}

std::string trimmed(const std::string& line) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return {};
    return line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
}

void removeAll(std::string& text, std::string_view part) {
    for (auto found = text.find(part); found != std::string::npos; found = text.find(part))
        text.erase(found, part.size());
}

/// Csound writes a type error on many lines: the types of the call and all types that the opcode accepts.
std::string readTypeError(std::string text, std::istream& stream) {
    constexpr std::size_t kMaxLength = 360;
    for (std::string raw; std::getline(stream, raw);) {
        const std::string line = trimmed(raw);
        if (line.starts_with("Line:"))
            break;
        if (!line.empty() && text.size() + line.size() < kMaxLength)
            text += (text.back() == ':' || line.starts_with("with ") ? " " : "; ") + line;
    }
    return text;
}

/// Changes a line number of the complete program to a line number of the generated code.
std::string withSectionLine(const std::string& line, const Orchestra& orchestra) {
    const std::size_t word = line.find("line ");
    if (word == std::string::npos)
        return line;
    const std::size_t start = word + 5;
    std::size_t end = start;
    while (end < line.size() && end < start + 6 && std::isdigit(static_cast<unsigned char>(line[end])) != 0)
        ++end;
    if (end == start)
        return line;
    const int number = std::stoi(line.substr(start, end - start));
    const bool inFx = number > orchestra.fxLine;
    const int sectionLine = number - (inFx ? orchestra.fxLine : orchestra.voiceLine);
    if (sectionLine < 1)
        return line;
    return line.substr(0, word) + (inFx ? "fx" : "voice") + " line " + std::to_string(sectionLine) +
           line.substr(end);
}

} // namespace

Orchestra makeOrchestra(const Part& part) {
    TableList tables;
    const GuardResult voice = guardCode(codeSection(part.code, "voice"), CodeRole::voice, tables);
    if (!voice.ok())
        return {{}, 0, 0, voice.error};
    const GuardResult fx = guardCode(codeSection(part.code, "fx"), CodeRole::fx, tables);
    if (!fx.ok())
        return {{}, 0, 0, fx.error};

    const std::string variables = knobVariables(part.knobs);
    Orchestra orchestra;
    std::string& text = orchestra.text;
    text = tables.definitions();
    // The third argument stops the oldest voice if a new note needs its place.
    text += "maxalloc 1, 64, 1\n"
            "instr 1\n"
            "octstart\n"
            "iNote = p4\n"
            "iVel = p5\n"
            "iDur = p3\n"
            "iFreq = cpsmidinn(iNote)\n";
    text += variables;
    text += "aL = 0\naR = 0\n";
    orchestra.voiceLine = countLines(text);
    text += voice.code;
    text += "\noctvoice aL, aR\nendin\ninstr 2\noctstart\n";
    text += variables;
    text += "aL, aR octbus\n";
    orchestra.fxLine = countLines(text);
    text += fx.code;
    text += "\noctoutput aL, aR\nendin\n"
            // Moves all notes to their release.
            "instr 3\nturnoff2_i 1, 0, 1\nendin\n"
            // Stops everything at once.
            "instr 4\nturnoff2_i 1, 0, 0\nturnoff2_i 2, 0, 0\nendin\n"
            // With cmake/PatchCsound.cmake, seed sets all random numbers of the instance.
            "instr 5\nseed 20011\nendin\n";
    return orchestra;
}

std::string describeErrors(const std::string& log, const Orchestra& orchestra) {
    constexpr std::size_t kMaxLines = 6;
    constexpr std::size_t kMaxLength = 700;
    std::vector<std::string> lines;
    std::istringstream stream(log);
    for (std::string raw; std::getline(stream, raw) && lines.size() < kMaxLines;) {
        std::string line = trimmed(raw);
        if (line.empty() || !isErrorLine(line))
            continue;
        if (line.find("Unable to find opcode entry") != std::string::npos)
            line = readTypeError(line, stream);
        removeAll(line, "syntax error, ");
        removeAll(line, "get_arg_type2: ");
        const std::string mapped = withSectionLine(line, orchestra);
        if (std::ranges::find(lines, mapped) == lines.end())
            lines.push_back(mapped);
    }
    std::string text;
    for (const std::string& line : lines)
        text += (text.empty() ? "" : " | ") + line;
    return text.substr(0, kMaxLength);
}

} // namespace octet::csound
