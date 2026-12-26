// Base64 for the clips in a JSON text (F5), as in RFC 4648 with padding. Only in this header, because the
// providers do not link the core library.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace octet {
namespace base64 {

inline constexpr std::string_view kDigits =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
inline constexpr std::uint8_t kNoDigit = 255;
/// For withoutBase64(). A path or a word in an error text is shorter, and a line of a wrapped text is longer.
inline constexpr std::size_t kMinDataLength = 72;

/// The value of each character, or kNoDigit.
inline constexpr auto kValues = [] {
    std::array<std::uint8_t, 256> values{};
    values.fill(kNoDigit);
    for (std::size_t i = 0; i < kDigits.size(); ++i)
        values[static_cast<unsigned char>(kDigits[i])] = static_cast<std::uint8_t>(i);
    return values;
}();

} // namespace base64

/// The length of the text that encodeBase64() writes.
constexpr std::size_t base64Size(std::size_t numBytes) {
    return (numBytes + 2) / 3 * 4;
}

inline std::string encodeBase64(std::string_view bytes) {
    std::string text;
    text.reserve(base64Size(bytes.size()));
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - i);
        std::uint32_t group = 0;
        for (std::size_t j = 0; j < 3; ++j)
            group = group << 8 | (j < count ? static_cast<unsigned char>(bytes[i + j]) : 0u);
        for (std::size_t j = 0; j < 4; ++j)
            text += j <= count ? base64::kDigits[group >> (18 - 6 * j) & 63u] : '=';
    }
    return text;
}

/// No value if the text is not exactly what encodeBase64() writes: no spaces, no lines and complete padding.
inline std::optional<std::string> decodeBase64(std::string_view text) {
    if (text.size() % 4 != 0)
        return std::nullopt;
    const std::size_t padding = text.ends_with("==") ? 2 : text.ends_with('=') ? 1 : 0;
    const std::string_view digits = text.substr(0, text.size() - padding);
    std::string bytes;
    bytes.reserve(text.size() / 4 * 3);
    std::uint32_t bits = 0;
    int numBits = 0;
    for (const char digit : digits) {
        const std::uint8_t value = base64::kValues[static_cast<unsigned char>(digit)];
        if (value == base64::kNoDigit)
            return std::nullopt;
        bits = (bits << 6 | value) & 0xffffu;
        numBits += 6;
        if (numBits >= 8) {
            numBits -= 8;
            bytes += static_cast<char>(bits >> numBits & 0xffu);
        }
    }
    if ((bits & ((1u << numBits) - 1u)) != 0) // the rest must be 0
        return std::nullopt;
    return bytes;
}

/// Replaces each long sequence of base64 digits. The error text of a service can repeat a part of the
/// request, and the clip must not go into a message (F5).
inline std::string withoutBase64(std::string_view text) {
    // JSON can have a backslash before a slash.
    const auto isData = [](char c) {
        return c == '\\' || c == '=' || base64::kValues[static_cast<unsigned char>(c)] != base64::kNoDigit;
    };
    std::string result;
    while (!text.empty()) {
        const auto end = std::find_if_not(text.begin(), text.end(), isData);
        const auto length = static_cast<std::size_t>(end - text.begin());
        result += length < base64::kMinDataLength ? text.substr(0, length) : std::string_view("[audio]");
        text.remove_prefix(length);
        if (!text.empty()) {
            result += text.front();
            text.remove_prefix(1);
        }
    }
    return result;
}

} // namespace octet
