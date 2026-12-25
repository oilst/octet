// Splits generated code into tokens. It accepts only the characters that the guard needs.
#pragma once
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace octet::csound {

/// The guard rejects the code. The message goes to the user and back to the model.
struct RejectedCode : std::runtime_error {
    RejectedCode(int sourceLine, const std::string& message)
        : std::runtime_error(message), line(sourceLine) {}
    int line;
};

enum class TokenKind { identifier, number, symbol, endOfLine, endOfCode };

struct Token {
    TokenKind kind = TokenKind::endOfCode;
    std::string text;
    int line = 1;

    bool is(std::string_view symbol) const { return kind == TokenKind::symbol && text == symbol; }
    bool isWord(std::string_view word) const { return kind == TokenKind::identifier && text == word; }
};

/// Throws RejectedCode.
std::vector<Token> tokenize(std::string_view text);

/// The text without its comments. The tokens stay the same. A line comment goes up to its line break, and a
/// block comment becomes a space. A block comment without an end goes up to the end of the text. The code can
/// have errors: this function does not reject it.
std::string removeComments(std::string_view text);

} // namespace octet::csound
