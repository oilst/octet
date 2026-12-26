// Reads the JSON texts that come from outside GrooveLM: files, the clipboard, answers of a model and messages
// of a different program. Only in this header, because the providers do not link the core library. Include it
// only where the program links nlohmann_json.
#pragma once
#include <algorithm>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace octet {

/// Makes the values of a JSON text for Json::sax_parse(), which gives the names of the functions. It leaves
/// out all values below `maxDepth`: the program does not use them, and hostile text thus uses less memory and
/// cannot use the complete stack later. Json::parse() with a callback does the same, but a list of many
/// objects then needs quadratic time.
class JsonReader {
public:
    using Json = nlohmann::json;

    /// No value if the text is not JSON. `error` then gets the reason for the user.
    static std::optional<Json> read(std::string_view text, std::size_t maxDepth,
                                    std::string* error = nullptr) {
        JsonReader reader(text, maxDepth);
        if (Json::sax_parse(text, &reader))
            return std::move(reader.root_);
        if (error != nullptr)
            *error = std::move(reader.error_);
        return std::nullopt;
    }

    bool null() { return addValue(nullptr); }
    bool boolean(bool value) { return addValue(value); }
    bool number_integer(Json::number_integer_t value) { return addValue(value); }
    bool number_unsigned(Json::number_unsigned_t value) { return addValue(value); }
    bool number_float(Json::number_float_t value, const std::string&) { return addValue(value); }
    bool string(std::string& value) { return addValue(std::move(value)); }
    bool binary(Json::binary_t&) { return false; } // not in a text
    bool key(std::string& name) {
        name_ = std::move(name);
        return true;
    }
    bool start_object(std::size_t) { return open(Json::object()); }
    bool start_array(std::size_t) { return open(Json::array()); }
    bool end_object() { return close(); }
    bool end_array() { return close(); }
    bool parse_error(std::size_t position, const std::string&, const Json::exception& problem) {
        const bool isTooLarge = dynamic_cast<const Json::out_of_range*>(&problem) != nullptr;
        error_ = isTooLarge ? "The JSON text has a number that is too large."
                            : "The JSON text has an error near line " + std::to_string(lineAt(position)) + ".";
        return false;
    }

private:
    JsonReader(std::string_view text, std::size_t maxDepth) : text_(text), maxDepth_(maxDepth) {}

    /// Returns the value at its place, or null if it is too deep.
    Json* add(Json value) {
        if (numDeep_ > 0 || open_.size() > maxDepth_)
            return nullptr;
        if (open_.empty())
            return &(root_ = std::move(value));
        Json& parent = *open_.back();
        return parent.is_array() ? &parent.emplace_back(std::move(value))
                                 : &(parent[name_] = std::move(value));
    }
    bool addValue(Json value) {
        add(std::move(value));
        return true;
    }
    bool open(Json value) {
        if (Json* const place = add(std::move(value)))
            open_.push_back(place); // the parent does not grow before close(), so this pointer stays correct
        else
            ++numDeep_;
        return true;
    }
    bool close() {
        if (numDeep_ > 0)
            --numDeep_;
        else
            open_.pop_back();
        return true;
    }
    std::ptrdiff_t lineAt(std::size_t position) const {
        const auto end = text_.begin() + static_cast<std::ptrdiff_t>(std::min(position, text_.size()));
        return 1 + std::count(text_.begin(), end, '\n');
    }

    const std::string_view text_;
    const std::size_t maxDepth_;
    Json root_;
    std::string error_;
    std::vector<Json*> open_; // the objects and lists that are not complete, from the root
    std::size_t numDeep_ = 0; // the same, but below maxDepth_
    std::string name_;        // of the next member
};

} // namespace octet
