// The answer of a model for the writing step, from the text of a part (G4, F7).
#pragma once
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <utility>

namespace octet::test {

/// The knob of an answer, for example with "filter" and 1 for kK13.
inline nlohmann::json& knobOf(nlohmann::json& answer, const char* page, int number) {
    return answer.at("knobs").at(page).at("knob" + std::to_string(number));
}

/// Turns the list of 16 knobs into the object with the four knob pages, and removes the length of the part,
/// because the format of an answer does not have it.
inline std::string toAnswer(const std::string& part) {
    auto answer = nlohmann::json::parse(part);
    const auto list = std::exchange(answer.at("knobs"), nlohmann::json::object());
    if (list.size() != 16)
        throw std::logic_error("An answer has 16 knobs");
    std::size_t index = 0;
    for (const char* page : {"texture", "shape", "effects", "filter"})
        for (int number = 1; number <= 4; ++number)
            answer["knobs"][page]["knob" + std::to_string(number)] = list[index++];
    answer.erase("bars");
    answer.erase("steps");
    return answer.dump();
}

} // namespace octet::test
