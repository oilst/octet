#include "plugin/KnobText.h"
#include <algorithm>
#include <cctype>
#include <locale>
#include <sstream>
#include <string>

namespace octet {
namespace {

std::string normalise(std::string_view text) {
    std::string result;
    for (const char c : text)
        if (!std::isspace(static_cast<unsigned char>(c)))
            result += c == ',' ? '.' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}

bool endsWith(const std::string& text, std::string_view ending) {
    return text.size() >= ending.size() &&
           text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

/// Uses `scaled` if only that value is in the range of the knob.
double chooseUnit(const Knob& knob, double plain, double scaled) {
    const auto inRange = [&](double v) { return v >= knob.min && v <= knob.max; };
    return !inRange(plain) && inRange(scaled) ? scaled : plain;
}

double toNative(const Knob& knob, const std::string& text, double number) {
    if (knob.unit == "%" && knob.max <= 1.5)
        return number / 100.0;
    if (knob.unit == "Hz") {
        if (endsWith(text, "k") || endsWith(text, "khz"))
            return number * 1000.0;
        return endsWith(text, "hz") ? number : chooseUnit(knob, number, number * 1000.0);
    }
    if (knob.unit == "s") {
        if (endsWith(text, "ms"))
            return number / 1000.0;
        return endsWith(text, "s") ? number : chooseUnit(knob, number, number / 1000.0);
    }
    return number;
}

} // namespace

std::optional<double> parseNumber(std::string_view text) {
    const auto clean = normalise(text);
    const auto first = clean.find_first_of("0123456789.-+");
    if (first == std::string::npos)
        return std::nullopt;
    const auto last = clean.find_first_not_of("0123456789.", first + 1);
    std::istringstream stream(clean.substr(first, last == std::string::npos ? last : last - first));
    stream.imbue(std::locale::classic()); // a host can change the global locale
    double number = 0.0;
    if (!(stream >> number))
        return std::nullopt;
    return number;
}

std::optional<double> parseKnobPosition(const Knob& knob, std::string_view text) {
    const auto number = parseNumber(text);
    if (!number)
        return std::nullopt;
    return knob.toNormalised(toNative(knob, normalise(text), *number));
}

std::string knobTextAt(Knob knob, double position) {
    knob.value = knob.fromNormalised(position);
    return knob.displayValue();
}

} // namespace octet
