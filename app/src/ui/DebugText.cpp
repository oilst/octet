#include "ui/DebugText.h"
#include <algorithm>
#include <string>

namespace octet {
namespace {

constexpr int kLongestCharacter = 4; // bytes

/// The number of bytes of the first character, or 0 if it is not good.
std::size_t firstCharacterBytes(std::string_view text) {
    if (text.front() == '\0') // the end of a text for JUCE
        return 0;
    const int available = juce::jmin(kLongestCharacter, static_cast<int>(text.size()));
    for (int bytes = 1; bytes <= available; ++bytes)
        if (juce::CharPointer_UTF8::isValidString(text.data(), bytes))
            return static_cast<std::size_t>(bytes);
    return 0;
}

juce::String nameText(std::string_view text) {
    return {text.data(), text.size()};
}

std::u32string foldedText(const juce::String& text) {
    std::u32string folded;
    for (auto character = text.getCharPointer(); !character.isEmpty(); ++character)
        folded += static_cast<char32_t>(juce::CharacterFunctions::toLowerCase(*character));
    return folded;
}

/// The fence is longer than each row of backticks in the text, so the text cannot end its block.
juce::String codeBlock(const juce::String& text, const juce::String& language) {
    int longest = 2;
    int current = 0;
    for (auto character = text.getCharPointer(); !character.isEmpty(); ++character) {
        current = *character == '`' ? current + 1 : 0;
        longest = juce::jmax(longest, current);
    }
    const auto fence = juce::String::repeatedString("`", longest + 1);
    return fence + language + "\n" + text + "\n" + fence + "\n";
}

juce::String audioLength(const LoggedRequest& request) {
    return juce::String(request.clipSeconds, 1) + " s";
}

} // namespace

juce::String nameOf(DebugRegister part) {
    switch (part) {
    case DebugRegister::prompt:
        return "Prompt";
    case DebugRegister::instructions:
        return "Instructions";
    case DebugRegister::format:
        return "Format";
    case DebugRegister::answer:
        return "Answer";
    case DebugRegister::error:
        return "Error";
    }
    return {};
}

juce::String textOf(const LoggedRequest& request, DebugRegister part) {
    switch (part) {
    case DebugRegister::prompt:
        return readableText(*request.prompt);
    case DebugRegister::instructions:
        return readableText(*request.instructions);
    case DebugRegister::format:
        return readableText(indentedJson(*request.schema));
    case DebugRegister::answer:
        return readableText(indentedJson(request.answer));
    case DebugRegister::error:
        return request.error.empty() ? juce::String("No error") : readableText(request.error);
    }
    return {};
}

juce::String readableText(std::string_view text) {
    std::string good;
    good.reserve(text.size());
    while (!text.empty()) {
        const std::size_t bytes = firstCharacterBytes(text);
        good += bytes > 0 ? text.substr(0, bytes) : std::string_view("\xef\xbf\xbd");
        text.remove_prefix(juce::jmax(bytes, std::size_t{1}));
    }
    return juce::String::fromUTF8(good.data(), static_cast<int>(good.size()));
}

juce::String timeText(const LoggedRequest& request) {
    return juce::Time(request.startedAt).formatted("%H:%M:%S");
}

juce::String durationText(double seconds) {
    return juce::String(seconds, 1) + " s";
}

juce::String summaryText(const LoggedRequest& request) {
    const auto lengthOf = [](const std::string& text) { return juce::String(readableText(text).length()); };
    juce::StringArray parts{readableText(request.provider), readableText(request.model),
                            "Instructions " + lengthOf(*request.instructions),
                            "Prompt " + lengthOf(*request.prompt),
                            "Answer " + lengthOf(request.answer) + " characters"};
    if (request.clipSeconds > 0.0)
        parts.add("Audio " + audioLength(request));
    return parts.joinIntoString(" | ");
}

juce::String markdownText(const LoggedRequest& request, double seconds) {
    juce::String text = "# Request of " + timeText(request) + "\n\n";
    const auto addFact = [&text](const juce::String& name, const juce::String& value) {
        text << "- " << name << ": " << value << "\n";
    };
    addFact("Track", juce::String(request.source.trackNumber) +
                         (request.source.trackTitle.empty()
                              ? juce::String()
                              : ", \"" + readableText(request.source.trackTitle) + "\""));
    addFact("Step", nameText(name(request.source.step)));
    addFact("Provider", readableText(request.provider));
    addFact("Model", readableText(request.model));
    addFact("Duration", durationText(seconds));
    addFact("Result", nameText(name(request.state)));
    if (request.clipSeconds > 0.0)
        addFact("Audio clip", audioLength(request) + ", not in this text");
    for (const auto part : kDebugRegisters) {
        const bool isJson = part == DebugRegister::format || part == DebugRegister::answer;
        text << "\n## " << nameOf(part) << "\n\n" << codeBlock(textOf(request, part), isJson ? "json" : "");
    }
    return text;
}

std::vector<int> findText(const juce::String& text, const juce::String& wanted) {
    std::vector<int> places;
    const auto searched = foldedText(text);
    const auto word = foldedText(wanted);
    if (word.empty())
        return places;
    for (auto place = searched.find(word); place != std::u32string::npos;
         place = searched.find(word, place + word.size()))
        places.push_back(static_cast<int>(place));
    return places;
}

} // namespace octet
