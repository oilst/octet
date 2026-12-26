#include "CodeGuard.h"
#include "OpcodeTable.h"
#include "Tokenizer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <locale>
#include <optional>
#include <sstream>

namespace octet::csound {
namespace {

constexpr int kFirstTable = 101;
constexpr std::size_t kMaxTables = 32;
constexpr int kMaxStatements = 400;
constexpr int kMaxArguments = 128;
constexpr int kMaxExpressionDepth = 64;
// Csound calls itself for each operator of an expression, so a long expression needs much stack.
constexpr int kMaxOperators = 200; // in one statement, with the function calls
constexpr double kMinTableSize = 16.0;
constexpr double kMaxTableSize = 65536.0;
constexpr double kMaxTableArgument = 100000.0;
// Many notes sound at the same time, so the delay lines of a voice must be short.
constexpr double kMaxVoiceDelaySeconds = 2.0;
// All delay lines of a section together.
constexpr double kMaxVoiceDelaySum = 4.0;
constexpr double kMaxFxDelaySum = 30.0;

/// Effect modules that need a large memory or much load. The code can have only some of them together.
struct ModuleLimit {
    int most;
    std::string_view names; // with ", " between them
};
constexpr std::array kModuleLimits = {
    ModuleLimit{1, "fx_plate"},
    ModuleLimit{3, "fx_space, fx_drift, fx_hall, fx_plate"},
    ModuleLimit{3, "fx_grains, fx_stretch, fx_looper, fx_spectral, fx_texture, fx_echo"},
    ModuleLimit{2, "fx_fold, fx_ring, fx_shift, fx_vocoder"},
};

// A tap must stay some samples below the length of its delay line.
constexpr double kDelayMargin = 0.0001;

std::optional<double> parseNumber(const std::string& text) {
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    double value = 0.0;
    if (!(stream >> value) || !std::isfinite(value))
        return std::nullopt;
    return value;
}

std::string formatNumber(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << value;
    return stream.str();
}

bool isOneOf(const std::string& word, std::initializer_list<std::string_view> words) {
    return std::ranges::find(words, word) != words.end();
}

/// An expression as safe text. The constant is set if the value is known before the performance.
struct Expression {
    std::string text;
    std::optional<double> constant;
};

std::optional<double> fold(const std::string& operation, std::optional<double> a, std::optional<double> b) {
    if (!a || !b)
        return std::nullopt;
    double result = 0.0;
    if (operation == "+")
        result = *a + *b;
    else if (operation == "-")
        result = *a - *b;
    else if (operation == "*")
        result = *a * *b;
    else if (operation == "/" && *b != 0.0)
        result = *a / *b;
    else
        return std::nullopt;
    return std::isfinite(result) ? std::optional(result) : std::nullopt;
}

constexpr int kPowerPrecedence = 6;

int precedence(const Token& token) {
    if (token.kind != TokenKind::symbol)
        return 0;
    if (token.text == "||")
        return 1;
    if (token.text == "&&")
        return 2;
    if (isOneOf(token.text, {"==", "!=", "<", ">", "<=", ">="}))
        return 3;
    if (isOneOf(token.text, {"+", "-"}))
        return 4;
    if (isOneOf(token.text, {"*", "/", "%"}))
        return 5;
    if (token.text == "^")
        return kPowerPrecedence;
    return 0;
}

class Guard {
public:
    Guard(std::string_view text, CodeRole role, TableList& tables)
        : tokens_(tokenize(text)), role_(role), tables_(tables) {}

    std::string run() {
        while (peek().kind != TokenKind::endOfCode) {
            if (peek().kind == TokenKind::endOfLine) {
                ++position_;
                continue;
            }
            if (++statements_ > kMaxStatements)
                reject("the code has too many statements");
            operators_ = 0;
            readStatement();
        }
        if (!blocks_.empty())
            reject("an 'endif' is missing");
        if (delayTime_ != 0.0)
            reject("a 'delayw' is missing: each delayr needs one delayw after it");
        return std::move(output_);
    }

    const std::vector<std::optional<int>>& chords() const { return chords_; }

private:
    struct Block {
        bool hasElse = false;
    };

    // --- tokens ---

    const Token& peek(std::size_t offset = 0) const {
        return tokens_[std::min(position_ + offset, tokens_.size() - 1)];
    }

    const Token& take() {
        const Token& token = peek();
        if (position_ + 1 < tokens_.size())
            ++position_;
        return token;
    }

    [[noreturn]] void reject(const std::string& message) const { throw RejectedCode(peek().line, message); }

    static std::string describe(const Token& token) {
        return token.kind == TokenKind::endOfLine || token.kind == TokenKind::endOfCode
                   ? "the end of the line"
                   : "'" + token.text + "'";
    }

    void countOperator() {
        if (++operators_ > kMaxOperators)
            reject("the statement is too long: use at most " + std::to_string(kMaxOperators) +
                   " operators and functions in one statement");
    }

    void expect(std::string_view symbol) {
        if (!peek().is(symbol))
            reject("expected '" + std::string(symbol) + "' but found " + describe(peek()));
        take();
    }

    void expectEndOfLine() {
        if (peek().kind != TokenKind::endOfLine)
            reject("unexpected " + describe(peek()) + ": write one statement on each line");
        take();
    }

    void write(int line, const std::string& statement) {
        while (outputLine_ < line) {
            output_ += '\n';
            ++outputLine_;
        }
        output_ += statement;
    }

    // --- names ---

    [[noreturn]] void rejectName(const std::string& name) const {
        if (isOneOf(name,
                    {"while",    "until",   "for",     "do",      "od",     "enduntil", "loop_lt",  "loop_le",
                     "loop_gt",  "loop_ge", "goto",    "kgoto",   "igoto",  "tigoto",   "cggoto",   "cigoto",
                     "ckgoto",   "cngoto",  "cnkgoto", "rigoto",  "timout", "reinit",   "rireturn", "break",
                     "continue", "switch",  "case",    "default", "endsw"}))
            reject("'" + name + "' is not allowed: do not use loops, jumps or labels");
        if (isOneOf(name, {"instr", "endin", "opcode", "endop", "struct", "declare", "xin", "xout", "void"}))
            reject("'" + name + "' is not allowed: write only the statements of one instrument body");
        if (isOneOf(name, {"out", "outs", "outch", "outc", "outh", "outq", "outall", "monitor"}))
            reject("'" + name + "' is not allowed: assign the output signal to aL and aR");
        if (isCsoundOpcode(name))
            reject("the opcode '" + name + "' is not allowed: use only the opcodes in the list");
        if (name.size() > 1 && name[0] == 'g' &&
            std::string_view("iakSfw").find(name[1]) != std::string_view::npos)
            reject("the global variable '" + name + "' is not allowed");
        if (name[0] == 'S')
            reject("the string variable '" + name + "' is not allowed");
        reject("the name '" + name +
               "' is not known: variable names start with i, k or a, and functions come from the list");
    }

    static bool isVariable(const std::string& name) {
        return name.size() > 1 && std::string_view("aik").find(name[0]) != std::string_view::npos &&
               !isCsoundOpcode(name) &&
               !isOneOf(name, {"kr", "ksmps", "if", "ithen", "kthen", "igoto", "kgoto", "ihold"});
    }

    void checkVariable(const std::string& name) const {
        if (!isVariable(name))
            rejectName(name);
    }

    // --- statements ---

    void readStatement() {
        const Token& first = peek();
        if (first.kind != TokenKind::identifier)
            reject("a statement cannot start with " + describe(first));
        if (isOneOf(first.text, {"if", "elseif", "else", "endif", "fi"}))
            readIf();
        else if (findOpcodeRule(first.text) != nullptr && !peek(1).is("=") && !peek(1).is(","))
            readOpcode({});
        else
            readAssignment();
        expectEndOfLine();
    }

    void readIf() {
        const Token keyword = take();
        if (keyword.text == "if") {
            blocks_.push_back({});
            writeCondition(keyword);
            return;
        }
        if (blocks_.empty())
            reject("'" + keyword.text + "' has no 'if'");
        if (delayTime_ != 0.0 && delayBlock_ == blocks_.size())
            reject("put delayr and its delayw in the same block");
        if (keyword.text == "elseif" || keyword.text == "else") {
            if (blocks_.back().hasElse)
                reject("'" + keyword.text + "' cannot come after 'else'");
            if (keyword.text == "elseif") {
                writeCondition(keyword);
                return;
            }
            blocks_.back().hasElse = true;
            write(keyword.line, "else");
            return;
        }
        blocks_.pop_back();
        write(keyword.line, "endif");
    }

    void writeCondition(const Token& keyword) {
        const std::string condition = readExpression().text;
        std::string then = peek().text;
        if (peek().kind != TokenKind::identifier || !isOneOf(then, {"then", "ithen", "kthen"}))
            reject("expected 'then' but found " + describe(peek()));
        take();
        // After 'ithen' Csound skips only the init pass of the block. Its opcodes then run without their
        // memory.
        if (then == "ithen")
            then = "then";
        write(keyword.line, keyword.text + " (" + condition + ") " + then);
    }

    void readAssignment() {
        const int line = peek().line;
        std::vector<std::string> outputs;
        do {
            if (!outputs.empty())
                expect(",");
            if (peek().kind != TokenKind::identifier)
                reject("expected a variable but found " + describe(peek()));
            outputs.push_back(take().text);
        } while (peek().is(","));

        if (peek().is(":"))
            reject("unexpected ':' after '" + outputs.back() +
                   "': do not use labels, and write variables without a type");
        if (outputs == std::vector<std::string>{"p3"}) {
            readDurationChange(line);
            return;
        }
        // A name before '(' or before another name can be an opcode that is not on the list.
        for (const std::string& name : outputs)
            checkVariable(name);
        if (peek().kind == TokenKind::identifier)
            readOpcode(outputs);
        else
            readEquals(line, outputs);
    }

    void readDurationChange(int line) {
        if (role_ == CodeRole::fx)
            reject("p3 is not allowed in the fx code");
        expect("=");
        write(line, "p3 = " + readExpression().text);
    }

    void readEquals(int line, const std::vector<std::string>& outputs) {
        const std::string operation = peek().text;
        if (peek().kind != TokenKind::symbol || !isOneOf(operation, {"=", "+=", "-=", "*=", "/="}))
            reject("expected '=' or an opcode after '" + outputs.back() + "' but found " + describe(peek()));
        take();
        if (outputs.size() == 1) {
            write(line, outputs[0] + " " + operation + " " + readExpression().text);
            return;
        }
        // Only an opcode gives more than one value: a1, a2 = reverbsc(...)
        if (operation != "=" || peek().kind != TokenKind::identifier || !peek(1).is("("))
            reject("only an opcode can give more than one value");
        readOpcode(outputs);
    }

    /// For some positions poscil reads one value after the end of its table. oscili gives the same sound.
    static std::string safeName(const OpcodeRule& rule) {
        return std::string(rule.replacement.empty() ? rule.name : rule.replacement);
    }

    static std::string joined(const std::vector<std::string>& parts) {
        std::string text;
        for (const std::string& part : parts)
            text += (text.empty() ? "" : ", ") + part;
        return text;
    }

    void readOpcode(const std::vector<std::string>& outputs) {
        const Token name = take();
        const OpcodeRule* rule = findOpcodeRule(name.text);
        if (rule == nullptr)
            rejectName(name.text);
        const bool callSyntax = hasCallSyntax();
        if (callSyntax)
            take();
        std::vector<Expression> arguments = readArguments(callSyntax ? ")" : "");
        if (callSyntax)
            take();
        followDelayLines(name.text, arguments);
        const std::string target = joined(outputs);
        if (name.text == "ftgenonce") {
            write(name.line, target + " = " + makeTable(arguments));
            return;
        }
        const std::string prefix = target.empty() ? "" : target + " ";
        write(name.line, prefix + safeName(*rule) + " " + joined(limitArguments(*rule, arguments)));
    }

    /// Separates `a1 tone (a2 + a3), 500` from `a1 tone(a2 + a3, 500)`.
    bool hasCallSyntax() const {
        if (!peek().is("("))
            return false;
        int depth = 0;
        std::size_t offset = 0;
        do {
            const Token& token = peek(offset++);
            depth += token.is("(") ? 1 : token.is(")") ? -1 : 0;
        } while (depth > 0);
        return peek(offset).kind == TokenKind::endOfLine;
    }

    /// Csound does not check that a deltap has a delay line and that its time fits in the line. The guard
    /// does.
    void followDelayLines(const std::string& opcode, const std::vector<Expression>& arguments) {
        if (opcode == "delayr") {
            if (delayTime_ != 0.0)
                reject("a 'delayw' is missing: end each delay line with delayw before the next delayr");
            if (arguments.empty() || !arguments[0].constant)
                reject("the time of delayr must be a plain number: the maximum delay in seconds");
            delayTime_ = *arguments[0].constant;
            delayBlock_ = blocks_.size();
        }
        if (opcode.starts_with("deltap") && delayTime_ == 0.0)
            reject("'" + opcode + "' must be between a delayr and its delayw");
        if (opcode == "delayw") {
            if (delayTime_ == 0.0 || delayBlock_ != blocks_.size())
                reject("'delayw' has no delayr before it in the same block");
            delayTime_ = 0.0;
        }
    }

    // --- expressions ---

    std::vector<Expression> readArguments(std::string_view end) {
        std::vector<Expression> arguments;
        const auto atEnd = [&] { return end.empty() ? peek().kind == TokenKind::endOfLine : peek().is(end); };
        while (!atEnd()) {
            if (!arguments.empty())
                expect(",");
            if (arguments.size() >= kMaxArguments)
                reject("an opcode has too many arguments");
            arguments.push_back(readExpression());
        }
        return arguments;
    }

    std::vector<std::string> limitArguments(const OpcodeRule& rule,
                                            const std::vector<Expression>& arguments) {
        checkSection(rule);
        noteChord(rule, arguments);
        std::vector<std::string> safe;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            if (!acceptsArgument(rule, static_cast<int>(i)))
                reject("the opcode '" + std::string(rule.name) + "' has too many arguments here: " +
                       "use at most " + std::to_string(rule.arguments.size()));
            safe.push_back(limitArgument(rule, static_cast<int>(i), arguments[i]));
        }
        addDelayTime(rule, arguments);
        if (!rule.fixedArguments.empty()) {
            if (arguments.size() != rule.arguments.size())
                reject("the opcode '" + std::string(rule.name) + "' needs " +
                       std::to_string(rule.arguments.size()) + " arguments");
            safe.emplace_back(rule.fixedArguments);
        }
        return safe;
    }

    /// The track plays a chord for each note, so the other tracks must know it (F2).
    void noteChord(const OpcodeRule& rule, const std::vector<Expression>& arguments) {
        constexpr std::size_t kChord = 2; // after the amplitude or the input, and the frequency
        if (!isOneOf(std::string(rule.name), {"syn_chord", "syn_strings", "syn_chip", "res_strings"}) ||
            arguments.size() <= kChord)
            return;
        const auto number = arguments[kChord].constant;
        chords_.push_back(number ? std::optional(static_cast<int>(std::lround(*number))) : std::nullopt);
    }

    void checkSection(const OpcodeRule& rule) {
        const std::string name(rule.name);
        if (rule.sections == CodeSections::voice && role_ != CodeRole::voice)
            reject("'" + name + "' works only in voice");
        if (rule.sections == CodeSections::fx && role_ != CodeRole::fx)
            reject("'" + name + "' works only in fx");
        if (rule.family == OpcodeFamily::moduleEffect)
            countModule(name);
    }

    void countModule(const std::string& name) {
        for (std::size_t i = 0; i < kModuleLimits.size(); ++i) {
            const auto& [most, names] = kModuleLimits[i];
            if ((std::string(names) + ",").find(name + ",") == std::string::npos ||
                ++moduleCounts_[i] <= most)
                continue;
            if (names == name)
                reject("use '" + name + "' at most " + std::to_string(most) +
                       (most == 1 ? " time" : " times"));
            reject("use at most " + std::to_string(most) + " of these together: " + std::string(names));
        }
    }

    /// Each delay line needs memory for its complete length, so the sum of the lengths has a limit.
    void addDelayTime(const OpcodeRule& rule, const std::vector<Expression>& arguments) {
        if (rule.family != OpcodeFamily::delay && rule.family != OpcodeFamily::effect)
            return;
        double seconds = 0.0; // vdelay has a range for its delay time and for its length: the length is last
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const ArgumentRange* range = rangeForArgument(rule, static_cast<int>(i));
            if (range != nullptr && arguments[i].constant && (range->code == 'D' || range->code == 'M'))
                seconds = *arguments[i].constant * (range->code == 'M' ? 0.001 : 1.0);
        }
        delaySum_ += std::max(0.0, seconds);
        const double most = role_ == CodeRole::voice ? kMaxVoiceDelaySum : kMaxFxDelaySum;
        if (delaySum_ > most)
            reject("the delay lines are too long: all delay times together can be at most " +
                   formatNumber(most) + " seconds in the " + (role_ == CodeRole::voice ? "voice" : "fx") +
                   " code");
    }

    std::string limitArgument(const OpcodeRule& rule, int index, const Expression& argument) const {
        const ArgumentRange* range = rangeForArgument(rule, index);
        if (range == nullptr)
            return argument.text;
        double high = range->high;
        if (role_ == CodeRole::voice && (range->code == 'D' || range->code == 'M'))
            high = kMaxVoiceDelaySeconds * (range->code == 'M' ? 1000.0 : 1.0);
        if (rule.name.starts_with("deltap"))
            high = delayTime_ - kDelayMargin;
        if (!argument.constant) {
            const std::string opcode = range->code == 'E' ? kDensityOpcode : kLimitOpcode;
            const std::string limits = formatNumber(range->low) + ", " + formatNumber(high);
            return opcode + "(" + argument.text + ", " + limits + ")";
        }
        if (*argument.constant < range->low || *argument.constant > high)
            reject("argument " + std::to_string(index + 1) + " of '" + std::string(rule.name) + "' is " +
                   formatNumber(*argument.constant) + ", but it must be from " + formatNumber(range->low) +
                   " to " + formatNumber(high));
        return argument.text;
    }

    std::string makeTable(const std::vector<Expression>& arguments) {
        if (arguments.size() < 5)
            reject("ftgenonce needs at least 5 arguments: 0, 0, size, GEN number, GEN arguments");
        for (const Expression& argument : arguments)
            if (!argument.constant)
                reject("all arguments of ftgenonce must be plain numbers");
        if (*arguments[0].constant != 0.0 || *arguments[1].constant != 0.0)
            reject("the first two arguments of ftgenonce must be 0");
        checkTableSize(*arguments[2].constant);
        checkGenerator(*arguments[3].constant);
        // Some generators count up to their arguments, so very large numbers take minutes.
        for (std::size_t i = 4; i < arguments.size(); ++i)
            if (!(std::abs(*arguments[i].constant) <= kMaxTableArgument))
                reject("the arguments of a GEN must be from -100000 to 100000");
        std::string text;
        for (std::size_t i = 2; i < arguments.size(); ++i)
            text += (text.empty() ? "" : ", ") + arguments[i].text;
        const int number = tables_.add(text);
        if (number == 0)
            reject("the code makes too many tables");
        return std::to_string(number);
    }

    void checkTableSize(double size) const {
        int exponent = 0;
        const bool powerOfTwo = std::frexp(size, &exponent) == 0.5;
        if (!powerOfTwo || size < kMinTableSize || size > kMaxTableSize)
            reject("the table size must be a power of two from " + formatNumber(kMinTableSize) + " to 65536");
    }

    void checkGenerator(double generator) const {
        // These generators make a table from numbers only. All others read files or other tables, or run
        // code.
        constexpr std::array<double, 12> kSafe = {2, 5, 7, 9, 10, 11, 13, 14, 16, 19, 20, 21};
        if (std::ranges::find(kSafe, std::abs(generator)) == kSafe.end())
            reject("GEN " + formatNumber(generator) +
                   " is not allowed: use GEN 2, 5, 7, 9, 10, 11, 13, 14, 16, 19, 20 or 21");
    }

    Expression readExpression() {
        if (++depth_ > kMaxExpressionDepth)
            reject("an expression is too complex");
        Expression condition = readBinary(1);
        if (peek().is("?")) {
            countOperator();
            take();
            const Expression whenTrue = readExpression();
            expect(":");
            const Expression whenFalse = readExpression();
            condition = {condition.text + " ? " + whenTrue.text + " : " + whenFalse.text, std::nullopt};
        }
        --depth_;
        return condition;
    }

    Expression readBinary(int lowest) {
        Expression left = readUnary();
        for (int level = precedence(peek()); level >= lowest; level = precedence(peek())) {
            countOperator();
            const std::string operation = take().text;
            const Expression right = readBinary(level + 1);
            left = {left.text + " " + operation + " " + right.text,
                    fold(operation, left.constant, right.constant)};
        }
        return left;
    }

    Expression readUnary() {
        if (!peek().is("-") && !peek().is("+") && !peek().is("!"))
            return readPrimary();
        countOperator();
        const std::string operation = take().text;
        if (++depth_ > kMaxExpressionDepth)
            reject("an expression is too complex");
        // As in Csound, a minus sign applies after '^' and '!' applies before all other operators.
        const Expression value = operation == "!" ? readUnary() : readBinary(kPowerPrecedence);
        --depth_;
        if (operation == "+")
            return value;
        // The parentheses keep '1 - -1' as two operators.
        std::optional<double> constant;
        if (operation == "-" && value.constant)
            constant = -*value.constant;
        return {"(" + operation + value.text + ")", constant};
    }

    Expression readPrimary() {
        const Token token = peek();
        if (token.kind == TokenKind::number)
            return readNumber();
        if (token.is("(")) {
            take();
            const Expression inner = readExpression();
            expect(")");
            return {"(" + inner.text + ")", inner.constant};
        }
        if (token.is("="))
            reject("use '==' to compare two values");
        if (token.kind != TokenKind::identifier)
            reject("expected a value but found " + describe(token));
        if (peek(1).is("("))
            return readCall("");
        const bool hasRate = peek(1).is(":") && peek(2).kind == TokenKind::identifier && peek(3).is("(") &&
                             isOneOf(peek(2).text, {"a", "i", "k"});
        if (hasRate && !isVariable(token.text))
            return readCall(peek(2).text);
        return readVariable();
    }

    Expression readNumber() {
        const std::optional<double> value = parseNumber(peek().text);
        if (!value)
            reject("'" + peek().text + "' is not a number");
        return {take().text, value};
    }

    Expression readVariable() {
        const std::string name = peek().text;
        const bool isField = role_ == CodeRole::voice && isOneOf(name, {"p3", "p4", "p5"});
        if (!isField && !isOneOf(name, {"sr", "kr", "ksmps"}))
            checkVariable(name);
        take();
        return {name, std::nullopt};
    }

    Expression readCall(const std::string& rate) {
        const std::string name = peek().text;
        const OpcodeRule* rule = findOpcodeRule(name);
        if (rule == nullptr)
            rejectName(name);
        if (isOneOf(name, {"delayr", "delayw", "init"}))
            reject("write '" + name + "' as a statement, not as a function");
        countOperator();
        position_ += rate.empty() ? 2 : 4;
        const std::vector<Expression> arguments = readArguments(")");
        take();
        followDelayLines(name, arguments);
        if (name == "ftgenonce")
            return {makeTable(arguments), std::nullopt};
        const std::string suffix = rate.empty() ? "" : ":" + rate;
        const std::string safeArguments = joined(limitArguments(*rule, arguments));
        return {safeName(*rule) + suffix + "(" + safeArguments + ")", std::nullopt};
    }

    std::vector<Token> tokens_;
    CodeRole role_;
    TableList& tables_;
    std::size_t position_ = 0;
    std::vector<Block> blocks_;
    double delayTime_ = 0.0; // the length of the open delay line, or 0
    std::size_t delayBlock_ = 0;
    int statements_ = 0;
    int operators_ = 0; // in the current statement
    int depth_ = 0;
    double delaySum_ = 0.0; // seconds
    std::array<int, kModuleLimits.size()> moduleCounts_{};
    std::vector<std::optional<int>> chords_;
    std::string output_;
    int outputLine_ = 1;
};

} // namespace

int TableList::add(const std::string& arguments) {
    auto found = std::ranges::find(arguments_, arguments);
    if (found == arguments_.end()) {
        if (arguments_.size() >= kMaxTables)
            return 0;
        found = arguments_.insert(arguments_.end(), arguments);
    }
    return kFirstTable + static_cast<int>(found - arguments_.begin());
}

std::string TableList::definitions() const {
    std::string text;
    for (std::size_t i = 0; i < arguments_.size(); ++i) {
        const std::string number = std::to_string(kFirstTable + static_cast<int>(i));
        text += "giTable" + number + " ftgen " + number + ", 0, " + arguments_[i] + "\n";
    }
    return text;
}

GuardResult guardCode(std::string_view text, CodeRole role, TableList& tables) {
    try {
        Guard guard(text, role, tables);
        std::string code = guard.run();
        return {std::move(code), {}, guard.chords()};
    } catch (const RejectedCode& rejected) {
        const char* section = role == CodeRole::voice ? "voice" : "fx";
        return {{}, std::string(section) + " line " + std::to_string(rejected.line) + ": " + rejected.what()};
    }
}

} // namespace octet::csound
