// What the window and the menu of the companion say about its state. Colour is never the only signal (U6).
#pragma once
#include "CompanionHost.h"
#include <string>
#include <vector>

namespace octet {

enum class Tone { good, busy, warning, bad, neutral };

struct StatusLine {
    std::string label;
    std::string value;
    Tone tone = Tone::neutral;
    bool operator==(const StatusLine&) const = default;
};

struct CompanionText {
    /// The complete state in some words, for the menu bar and the head of the window.
    std::string summary;
    Tone tone = Tone::neutral;
    std::vector<StatusLine> lines; // the number of the lines never changes
    /// What is wrong and what the user must do. Empty if there is nothing to do.
    std::string noticeTitle;
    std::string notice;
    bool operator==(const CompanionText&) const = default;
};

CompanionText describe(const CompanionState&);

} // namespace octet
