#include "Tokenizer.h"
#include <algorithm>
#include <array>

namespace octet::csound {
namespace {

constexpr std::size_t kMaxCodeBytes = 20000;
constexpr std::size_t kMaxWordLength = 64;
constexpr int kMaxNesting = 48;

// Not std::isalpha and its relatives: these depend on the locale of the host.
bool isDigit(char c) {
    return c >= '0' && c <= '9';
}
bool isWordStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isWordPart(char c) {
    return isWordStart(c) || isDigit(c);
}

class Tokenizer {
public:
    explicit Tokenizer(std::string_view text) : text_(text) {}

    std::vector<Token> run() {
        if (text_.size() > kMaxCodeBytes)
            reject("the code is too long (the limit is " + std::to_string(kMaxCodeBytes) + " characters)");
        while (position_ < text_.size())
            readNext();
        if (nesting_ > 0)
            reject("a ')' is missing");
        add(TokenKind::endOfLine, "");
        add(TokenKind::endOfCode, "");
        return std::move(tokens_);
    }

private:
    char at(std::size_t offset = 0) const {
        return position_ + offset < text_.size() ? text_[position_ + offset] : '\0';
    }

    bool startsWith(std::string_view prefix) const { return text_.substr(position_).starts_with(prefix); }

    [[noreturn]] void reject(const std::string& message) const { throw RejectedCode(line_, message); }

    void add(TokenKind kind, std::string text) { tokens_.push_back({kind, std::move(text), line_}); }

    void readNext() {
        const char c = at();
        if (c == ' ' || c == '\t')
            ++position_;
        else if (c == '\n' || c == '\r')
            readLineEnd();
        else if (c == ';' || startsWith("//"))
            skipLine();
        else if (startsWith("/*"))
            skipBlockComment();
        else if (c == '\\')
            readContinuation();
        else if (isDigit(c) || (c == '.' && isDigit(at(1))))
            readNumber();
        else if (isWordStart(c))
            readWord();
        else
            readSymbol();
    }

    void skipLineBreak() {
        position_ += startsWith("\r\n") ? 2 : 1;
        ++line_;
    }

    /// Csound joins lines inside parentheses, after a comma and after an operator.
    void readLineEnd() {
        const bool afterOperator =
            !tokens_.empty() && tokens_.back().kind == TokenKind::symbol && !tokens_.back().is(")");
        if (nesting_ == 0 && !afterOperator)
            add(TokenKind::endOfLine, "");
        skipLineBreak();
    }

    void skipLine() {
        while (position_ < text_.size() && at() != '\n' && at() != '\r')
            ++position_;
    }

    void skipBlockComment() {
        position_ += 2;
        while (!startsWith("*/")) {
            if (position_ >= text_.size())
                reject("the comment that starts with '/*' has no end");
            if (at() == '\n' || at() == '\r')
                skipLineBreak();
            else
                ++position_;
        }
        position_ += 2;
    }

    void readContinuation() {
        ++position_;
        while (at() == ' ' || at() == '\t')
            ++position_;
        if (at() == ';' || startsWith("//"))
            skipLine();
        if (at() != '\n' && at() != '\r')
            reject("'\\' is only allowed at the end of a line");
        skipLineBreak();
    }

    void readNumber() {
        const std::size_t start = position_;
        if (startsWith("0dbfs") && !isWordPart(at(5))) {
            position_ += 5;
            add(TokenKind::number, "1");
            return;
        }
        while (isDigit(at()))
            ++position_;
        if (at() == '.')
            ++position_;
        while (isDigit(at()))
            ++position_;
        readExponent();
        const std::string number(text_.substr(start, position_ - start));
        if (isWordPart(at()) || at() == '.')
            reject("'" + number + at() + "' is not a number");
        if (number.size() > 24)
            reject("a number has too many digits");
        add(TokenKind::number, number);
    }

    void readExponent() {
        if (at() != 'e' && at() != 'E')
            return;
        const std::size_t sign = at(1) == '+' || at(1) == '-' ? 1 : 0;
        if (!isDigit(at(1 + sign)))
            return;
        position_ += 1 + sign;
        while (isDigit(at()))
            ++position_;
    }

    void readWord() {
        const std::size_t start = position_;
        while (isWordPart(at()))
            ++position_;
        if (position_ - start > kMaxWordLength)
            reject("a name is too long");
        add(TokenKind::identifier, std::string(text_.substr(start, position_ - start)));
    }

    void readSymbol() {
        static constexpr std::array<std::string_view, 25> kSymbols = {
            "==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "=", "+", "-",
            "*",  "/",  "%",  "^",  "(",  ")",  ",",  "?",  ":",  "<",  ">", "!"};
        const auto found =
            std::ranges::find_if(kSymbols, [this](std::string_view symbol) { return startsWith(symbol); });
        if (found == kSymbols.end())
            rejectCharacter();
        if (*found == "(" && ++nesting_ > kMaxNesting)
            reject("there are too many nested parentheses");
        if (*found == ")" && --nesting_ < 0)
            reject("a ')' has no '('");
        add(TokenKind::symbol, std::string(*found));
        position_ += found->size();
    }

    [[noreturn]] void rejectCharacter() const {
        const char c = at();
        if (c == '"' || c == '{' || c == '}')
            reject("text strings are not allowed: there are no files, channels or named instruments");
        if (c == '#')
            reject("'#' is not allowed: do not use #include, #define or other preprocessor commands");
        if (c == '$')
            reject("'$' is not allowed: do not use macros");
        if (c == '[' || c == ']')
            reject("arrays are not allowed");
        if (static_cast<unsigned char>(c) >= 0x80 || static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
            reject("the code contains a character that is not plain ASCII text");
        reject(std::string("the character '") + c + "' is not allowed");
    }

    std::string_view text_;
    std::size_t position_ = 0;
    int line_ = 1;
    int nesting_ = 0;
    std::vector<Token> tokens_;
};

} // namespace

std::vector<Token> tokenize(std::string_view text) {
    return Tokenizer(text).run();
}

std::string removeComments(std::string_view text) {
    const auto isLineBreak = [](char c) { return c == '\n' || c == '\r'; };
    std::string result;
    result.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const std::string_view rest = text.substr(i);
        if (rest.starts_with(';') || rest.starts_with("//")) {
            while (i < text.size() && !isLineBreak(text[i]))
                ++i;
        } else if (rest.starts_with("/*")) {
            const std::size_t end = text.find("*/", i + 2);
            result += ' '; // without the line breaks of the comment, because they do not end a statement
            i = end == text.npos ? text.size() : end + 2;
        } else {
            result += text[i++];
        }
    }
    return result;
}

} // namespace octet::csound
