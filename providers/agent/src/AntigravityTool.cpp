#include "AntigravityTool.h"
#include "companion_protocol.h"
#include <algorithm>
#include <cctype>
#include <utility>

namespace octet {
namespace agent {
namespace {

/// The prompt contains text of the user and of other tracks. The tool must only write text, so a prompt can
/// never make it read a file, open an address or start a command. A headless run refuses what is denied.
constexpr const char* kSettings =
    R"json({"permissions":{"deny":["read_file(*)","write_file(*)","read_url(*)","execute_url(*)",)json"
    R"json("download_url(*)","command(*)","mcp(*)"]}})json";
/// With a schema, the tool gives the model a function for the final answer. A text that forbids all functions
/// makes the model think about this contradiction for minutes.
constexpr const char* kDirectAnswer =
    "Give your final answer at once. If there is a function for the final answer, use only that function. Do "
    "not use other tools, files, commands or the network. Do not ask questions.";

/// Calls `use` for each line, without the line end.
template <typename Function> void forEachLine(std::string_view text, const Function& use) {
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        use(line);
    }
}

/// True if the number is not a part of a longer number or of an identifier.
bool containsNumber(std::string_view text, std::string_view number) {
    const auto isPartOfWord = [&](std::size_t at) {
        return at < text.size() && std::isalnum(static_cast<unsigned char>(text[at])) != 0;
    };
    for (std::size_t at = text.find(number); at != std::string_view::npos; at = text.find(number, at + 1))
        if (!(at > 0 && isPartOfWord(at - 1)) && !isPartOfWord(at + number.size()))
            return true;
    return false;
}

/// The member of the result, or of the event if the result does not have it.
const Json& resultMember(const Json& event, const char* key) {
    const Json& value = member(member(event, "result"), key);
    return value.is_null() ? member(event, key) : value;
}

std::string toText(const Json& value) {
    return value.is_string() ? value.get<std::string>() : value.is_null() ? std::string() : toLine(value);
}

std::string readError(const Json& event) {
    const Json& error = resultMember(event, "error");
    if (const std::string message = readText(error, "message"); !message.empty())
        return message;
    if (std::string text = toText(error); !text.empty())
        return text;
    const std::string status = toText(resultMember(event, "status"));
    const bool isGood = status.empty() || status == "SUCCESS";
    return isGood ? std::string() : "The run ended with the status " + status + ".";
}

} // namespace

std::string AntigravityTool::name() const {
    return kDefaultToolName;
}

std::vector<std::string> AntigravityTool::runArguments(const ModelRequest& request,
                                                       const RunFiles& files) const {
    std::vector<std::string> arguments{"--input-format", "stream-json", "--output-format", "stream-json"};
    arguments.insert(arguments.end(), {"--print-timeout", "150s", "--mode", "plan", "--sandbox"});
    arguments.insert(arguments.end(), {"--disable-slash-commands", "--settings", kSettings});
    arguments.insert(arguments.end(), {"--log-file", files.log});
    if (!files.schema.empty())
        arguments.insert(arguments.end(), {"--json-schema", files.schema});
    if (!request.model.empty())
        arguments.insert(arguments.end(), {"--model", request.model});
    // A simple request has no other arguments: the names of the models already contain the effort, and the
    // tool refuses --effort together with such a name.
    return arguments;
}

/// The prompt goes to stdin, because other users of the computer can see the arguments of a process. There
/// is no argument for a system text, so it is the first part of the message.
std::string AntigravityTool::runInput(const ModelRequest& request) const {
    std::string content;
    for (const std::string& text : {request.system, std::string(kDirectAnswer), request.prompt})
        if (!text.empty())
            content += (content.empty() ? "" : "\n\n") + text;
    const Json message = {{"content", content}};
    const Json event = {{"event", "user"}, {"message", message}};
    return toLine(event) + '\n';
}

CommandLineTool::Output AntigravityTool::readOutput(std::string_view output) const {
    Output answer;
    forEachLine(output, [&](std::string_view line) {
        const auto event = parseJson(line);
        if (!event)
            return;
        for (const Json* source : {&*event, &member(*event, "result")})
            if (std::string model = readText(*source, "model"); !model.empty())
                answer.model = std::move(model);
        if (readText(*event, "event") != "result")
            return;
        answer.error = readError(*event);
        answer.text = toText(resultMember(*event, "structured_output"));
        if (answer.text.empty())
            answer.text = toText(resultMember(*event, "response"));
    });
    return answer;
}

/// Each line has the name for --model, spaces, and the name for the user.
std::vector<ModelChoice> AntigravityTool::readModels(std::string_view output) const {
    constexpr std::string_view spaces = " \t";
    std::vector<ModelChoice> models;
    forEachLine(output, [&](std::string_view line) {
        line.remove_prefix(std::min(line.find_first_not_of(spaces), line.size()));
        line = line.substr(0, line.find_last_not_of(spaces) + 1);
        const std::string_view id = line.substr(0, line.find_first_of(spaces));
        if (!isModelName(id) || line.back() == ':') // a title, not a model
            return;
        std::string_view name = line.substr(id.size());
        name.remove_prefix(std::min(name.find_first_not_of(spaces), name.size()));
        models.push_back({std::string(id), std::string(name.empty() ? id : name)});
    });
    return models;
}

ConnectionState AntigravityTool::readFailure(std::string_view errorText) const {
    const auto contains = [&](const char* part) { return errorText.find(part) != std::string_view::npos; };
    if (contains("authentication required"))
        return ConnectionState::notSignedIn;
    // This is a guess: the documentation of the tool does not tell the errors of the quota.
    const bool isLimit = contains("quota") || contains("rate limit") || contains("resource_exhausted") ||
                         containsNumber(errorText, "429");
    return isLimit ? ConnectionState::rateLimited : ConnectionState::error;
}

} // namespace agent

std::unique_ptr<AgentTool> makeAntigravityTool(std::string executable, AgentToolLimits limits) {
    return std::make_unique<agent::AntigravityTool>(std::move(executable), limits);
}

} // namespace octet
