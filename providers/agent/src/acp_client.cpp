#include "acp_client.h"
#include "child_dialogue.h"
#include "companion_protocol.h"
#include "octet/core/Base64.h"
#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <utility>

namespace octet::agent {
namespace {

constexpr int kAcpVersion = 1;
// The errors of JSON-RPC and of the protocol.
constexpr int kNotSignedIn = -32000;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParameters = -32602;

char lowerCase(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isSameWord(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return lowerCase(x) == lowerCase(y); });
}

/// A session option, for example the model. The id and the category are often the same word.
const Json& findOption(const Json& options, const char* name) {
    static const Json none;
    if (options.is_array())
        for (const char* key : {"id", "category"})
            for (const Json& option : options)
                if (readText(option, key) == name)
                    return option;
    return none;
}

/// The value of the option that has this value or this name, or an empty text. The values can be in groups.
std::string findValue(const Json& choices, std::string_view wanted) {
    if (!choices.is_array())
        return {};
    for (const char* key : {"value", "name"})
        for (const Json& choice : choices)
            if (isSameWord(readText(choice, key), wanted))
                return readText(choice, "value");
    for (const Json& choice : choices)
        if (std::string value = findValue(member(choice, "options"), wanted); !value.empty())
            return value;
    return {};
}

/// Splits "gemini-3-pro-high" into the model and the effort. The effort is empty if the name has none.
std::pair<std::string_view, std::string_view> splitEffort(std::string_view model) {
    for (const std::string_view effort : {"xhigh", "high", "medium", "low"})
        if (model.size() > effort.size() + 1 && model.ends_with(effort) &&
            model[model.size() - effort.size() - 1] == '-')
            return {model.substr(0, model.size() - effort.size() - 1), effort};
    return {model, {}};
}

class AcpSession {
public:
    AcpSession(const AcpRun& run, CancelToken& token) : run_(run), dialogue_(run.command, token) {}

    AcpResult run() {
        if (canHear() && openSession() && selectOptions())
            sendPrompt();
        finish();
        return std::move(result_);
    }

private:
    struct Reply {
        Json result;
        int errorCode = 0;
        std::string error; // empty: there is a result
    };

    // --- the steps. False: the run is at its end, and result_ has the reason ---

    bool canHear() {
        const auto reply =
            ask("initialize", {{"protocolVersion", kAcpVersion}, {"clientCapabilities", Json::object()}});
        if (!reply) {
            // An old version of the program does not know the protocol, and ends.
            if (dialogue_.end().value_or(ChildResult::End::exited) == ChildResult::End::exited)
                result_.end = AcpResult::End::noAudio;
            return false;
        }
        const Json& abilities = member(member(reply->result, "agentCapabilities"), "promptCapabilities");
        const bool isGood =
            member(reply->result, "protocolVersion") == kAcpVersion && member(abilities, "audio") == true;
        return isGood || giveUpAudio();
    }

    bool openSession() {
        const auto reply = ask("session/new", {{"cwd", run_.command.folder}, {"mcpServers", Json::array()}});
        if (!reply)
            return false;
        result_.sessionId = readText(reply->result, "sessionId");
        options_ = member(reply->result, "configOptions");
        if (!reply->error.empty())
            return fail(*reply);
        if (result_.sessionId.empty())
            return fail("The program did not start a session.");
        return true;
    }

    /// The mode "plan" is one of the measures against tools, so there is no request without it. The program
    /// can change an option by itself at any time. The second request brings all changes that it sent before.
    bool selectOptions() {
        if (!selectModel())
            return false;
        const std::string plan = findValue(member(findOption(options_, "mode"), "options"), "plan");
        return !plan.empty() ? setOption("mode", plan) && setOption("mode", plan) : giveUpAudio();
    }

    bool selectModel() {
        if (run_.model.empty())
            result_.model = selected_["model"] = currentValue("model");
        else if (!selectWantedModel())
            return false;
        return run_.acceptsAudio(result_.model) || giveUpAudio();
    }

    /// The names of the headless mode contain the effort. The protocol can have it as a separate option.
    /// Without the exact model and effort of the user, the headless mode does the request.
    bool selectWantedModel() {
        result_.model = run_.model;
        const Json choices = member(findOption(options_, "model"), "options");
        if (const std::string value = findValue(choices, run_.model); !value.empty())
            return setOption("model", value);
        const auto [model, effort] = splitEffort(run_.model);
        const std::string value = effort.empty() ? std::string() : findValue(choices, model);
        if (value.empty())
            return giveUpAudio();
        if (!setOption("model", value)) // the levels depend on the model
            return false;
        const Json levels = member(findOption(options_, "thought_level"), "options");
        std::string level = findValue(levels, effort);
        if (level.empty() && effort == "xhigh")
            level = findValue(levels, "extra"); // the documentation of the tool has this name
        return !level.empty() ? setOption("thought_level", level) : giveUpAudio();
    }

    bool setOption(const char* name, const std::string& value) {
        const std::string id = readText(findOption(options_, name), "id");
        const auto reply = ask("session/set_config_option",
                               {{"sessionId", result_.sessionId}, {"configId", id}, {"value", value}});
        if (!reply)
            return false;
        if (reply->errorCode == kNotSignedIn)
            return fail(*reply);
        // The answer has the state of all options.
        options_ = member(reply->result, "configOptions");
        selected_[name] = value;
        return hasSelectedOptions() || giveUpAudio();
    }

    std::string currentValue(const std::string& name) const {
        return readText(findOption(options_, name.c_str()), "currentValue");
    }
    /// A new value of one option can also change another one.
    bool hasSelectedOptions() const {
        return std::all_of(selected_.begin(), selected_.end(),
                           [&](const auto& option) { return currentValue(option.first) == option.second; });
    }

    void sendPrompt() {
        Json audio{{"type", "audio"}, {"mimeType", "audio/wav"}};
        audio["data"] = encodeBase64(run_.clip->wav);
        Json blocks = Json::array({{{"type", "text"}, {"text", run_.text}}});
        blocks.push_back(std::move(audio));
        Json parameters{{"sessionId", result_.sessionId}};
        parameters["prompt"] = std::move(blocks);
        isAnswering_ = true;
        const auto reply = ask("session/prompt", std::move(parameters));
        if (!reply)
            return;
        isAnswering_ = false;
        if (!reply->error.empty()) {
            fail(*reply);
        } else if (const std::string reason = readText(reply->result, "stopReason"); reason == "end_turn") {
            result_.end = AcpResult::End::answered;
            result_.usedAudio = run_.acceptsAudio(result_.model);
        } else {
            fail("The run ended with the status " + (reason.empty() ? "unknown" : reason) + ".");
        }
    }

    // --- the failures ---

    bool giveUpAudio() {
        result_.end = AcpResult::End::noAudio;
        return false;
    }
    bool fail(std::string error) {
        result_.error = std::move(error);
        return false;
    }
    bool fail(const Reply& reply) {
        result_.needsSignIn = reply.errorCode == kNotSignedIn;
        // Only the prompt has the clip. Before, a wrong parameter is an error of GrooveLM.
        result_.isClipRefused = reply.errorCode == kInvalidParameters && !result_.sessionId.empty();
        return fail(reply.error);
    }

    void finish() {
        // A cancel in the middle of a message must not add a second one.
        const Json cancel{{"jsonrpc", "2.0"},
                          {"method", "session/cancel"},
                          {"params", {{"sessionId", result_.sessionId}}}};
        const bool wasStopped = result_.end == AcpResult::End::failed && isAnswering_;
        result_.child = dialogue_.finish(wasStopped ? toLine(cancel) : std::string());
        // The program can repeat a part of the request in its errors.
        result_.error = withoutBase64(result_.error);
        result_.child.errors = withoutBase64(result_.child.errors);
    }

    // --- the messages ---

    /// Sends a request and does the work of all messages until its answer comes. Nothing: there is no answer.
    std::optional<Reply> ask(const char* method, Json parameters) {
        const int id = ++lastId_;
        Json message{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}};
        message["params"] = std::move(parameters);
        send(message);
        while (const auto line = dialogue_.readLine()) {
            const auto answer = parseJson(*line);
            if (!answer) // for example a warning
                continue;
            if (member(*answer, "method").is_string()) {
                handle(*answer);
                if (result_.hasUsedTool)
                    return std::nullopt;
            } else if (member(*answer, "id") == id) {
                return readReply(*answer);
            }
        }
        return std::nullopt;
    }

    static Reply readReply(const Json& answer) {
        Reply reply;
        reply.result = member(answer, "result");
        const Json& error = member(answer, "error");
        if (error.is_null())
            return reply;
        if (const Json& code = member(error, "code"); code.is_number_integer())
            reply.errorCode = code.get<int>();
        reply.error = readText(error, "message");
        // The reason is often only in the details, for example the text of a quota error.
        if (const Json& data = member(error, "data"); !data.is_null())
            reply.error += (reply.error.empty() ? "" : " ") +
                           (data.is_string() ? data.get<std::string>() : toLine(data));
        if (reply.error.empty())
            reply.error = "The error has no text.";
        return reply;
    }

    void send(const Json& message) { dialogue_.write(toLine(message)); }

    /// A message that is not an answer. With an id, the program waits for an answer.
    void handle(const Json& message) {
        const std::string method = readText(message, "method");
        if (method == "session/update")
            return readUpdate(member(message, "params"));
        const Json& id = member(message, "id");
        if (id.is_null())
            return;
        Json answer{{"jsonrpc", "2.0"}, {"id", id}};
        if (method == "session/request_permission")
            answer["result"] = {{"outcome", {{"outcome", "cancelled"}}}};
        else
            answer["error"] = {{"code", kMethodNotFound}, {"message", "GrooveLM does not have this method."}};
        send(answer);
    }

    void readUpdate(const Json& parameters) {
        const Json& update = member(parameters, "update");
        const std::string kind = readText(update, "sessionUpdate");
        if (kind == "tool_call" || kind == "tool_call_update") {
            // A tool that GrooveLM refused goes from "pending" to "failed".
            const std::string status = readText(update, "status");
            result_.hasUsedTool = result_.hasUsedTool || status == "in_progress" || status == "completed";
        }
        if (readText(parameters, "sessionId") != result_.sessionId)
            return;
        if (kind == "config_option_update")
            changeOptions(member(update, "configOptions"));
        else if (isAnswering_ && kind == "agent_message_chunk")
            result_.text += readText(member(update, "content"), "text");
    }

    /// Before the prompt, selectOptions() finds a change. After it, a different model gives the answer.
    void changeOptions(const Json& options) {
        if (!options.is_array())
            return;
        options_ = options;
        const std::string model = currentValue("model");
        if (isAnswering_ && !model.empty() && model != selected_["model"])
            result_.model = selected_["model"] = model;
    }

    const AcpRun& run_;
    ChildDialogue dialogue_;
    AcpResult result_;
    Json options_;
    std::map<std::string, std::string> selected_; // the options that must keep their value until the prompt
    int lastId_ = 0;
    bool isAnswering_ = false; // the program has the prompt, and its answer is not complete
};

} // namespace

AcpResult runAcp(const AcpRun& run, CancelToken& token) {
    return AcpSession(run, token).run();
}

} // namespace octet::agent
