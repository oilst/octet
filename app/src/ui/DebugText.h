// The texts of the debug panel (F13).
#pragma once
#include "octet/core/RequestLog.h"
#include <juce_core/juce_core.h>
#include <string_view>
#include <vector>

namespace octet {

/// The parts of a request that the panel shows, in the order of their buttons.
enum class DebugRegister { prompt, instructions, format, answer, error };
inline constexpr DebugRegister kDebugRegisters[] = {DebugRegister::prompt, DebugRegister::instructions,
                                                    DebugRegister::format, DebugRegister::answer,
                                                    DebugRegister::error};
juce::String nameOf(DebugRegister);
/// Empty if the request has no answer.
juce::String textOf(const LoggedRequest&, DebugRegister);

/// Each byte that is not UTF-8 becomes a replacement character, because a text can come from a program that
/// has an error.
juce::String readableText(std::string_view);
juce::String timeText(const LoggedRequest&); // "14:30:05"
juce::String durationText(double seconds);   // "12.4 s"
/// One line with the provider, the model and the lengths.
juce::String summaryText(const LoggedRequest&);
/// The complete request and its answer.
juce::String markdownText(const LoggedRequest&, double seconds);

/// The places of `wanted`, without a difference between capital and small letters. They do not overlap.
std::vector<int> findText(const juce::String& text, const juce::String& wanted);

} // namespace octet
