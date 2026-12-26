// The Agent Client Protocol with a script in the place of the tool (F5).
#include "../../providers/agent/src/acp_client.h"
#include "../../providers/agent/src/program_search.h"
#include "AcpTestSupport.h"
#include "octet/core/Base64.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <optional>

using namespace octet;
using namespace octet::test;
using agent::AcpResult;
using agent::AcpRun;
using End = agent::ChildResult::End;

namespace {

const std::string kPlan = "mode=plan"; // GrooveLM sets it two times

constexpr std::chrono::milliseconds kLongTime{kPatience};

struct AcpRig {
    explicit AcpRig(const std::string& changes = "") {
        // Not a new script, because macOS examines each new program for about a second.
        run.command.executable = "/usr/bin/perl";
        run.command.arguments = {acpProgram(folder, changes)};
        run.command.environment = agent::childEnvironment();
        run.command.folder = folder / "work";
        run.command.limit = kLongTime;
        std::filesystem::create_directory(run.command.folder);
        run.text = "TEXT";
        run.clip = makeClip();
        run.model = "gemini-4-neon";
        run.acceptsAudio = [](std::string_view model) { return model.starts_with("gemini-"); };
    }
    AcpResult start() { return agent::runAcp(run, token); }
    bool hasPrompt() const {
        const auto list = methods(folder);
        return std::find(list.begin(), list.end(), "session/prompt") != list.end();
    }

    TestFolder folder;
    AcpRun run;
    CancelToken token;
};

/// The options that the client set, for example "model=gemini-5".
std::vector<std::string> setOptions(const TestFolder& folder) {
    std::vector<std::string> list;
    for (const Json& message : messages(folder))
        if (message.value("method", "") == "session/set_config_option")
            list.push_back(message["params"]["configId"].get<std::string>() + "=" +
                           message["params"]["value"].get<std::string>());
    return list;
}

Json parametersOf(const TestFolder& folder, const std::string& method) {
    for (const Json& message : messages(folder))
        if (message.value("method", "") == method)
            return message["params"];
    return {};
}

} // namespace

TEST_CASE("A request with audio is one session with these messages (F5)") {
    AcpRig rig;
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK(result.text == R"({"title":"Bass"})");
    CHECK(result.model == "gemini-4-neon");
    CHECK(result.sessionId == "session-1");
    CHECK(result.usedAudio);
    CHECK(result.error == "");

    CHECK(methods(rig.folder) == std::vector<std::string>{"initialize", "session/new",
                                                          "session/set_config_option",
                                                          "session/set_config_option",
                                                          "session/set_config_option", "session/prompt"});
    for (const Json& message : messages(rig.folder)) {
        CHECK(message["jsonrpc"] == "2.0");
        CHECK(message["id"].is_number_integer());
    }
    CHECK(parametersOf(rig.folder, "initialize") ==
          Json{{"protocolVersion", 1}, {"clientCapabilities", Json::object()}});
    CHECK(parametersOf(rig.folder, "session/new") ==
          Json{{"cwd", rig.folder / "work"}, {"mcpServers", Json::array()}});
    CHECK(setOptions(rig.folder) == std::vector<std::string>{"model=gemini-4-neon", kPlan, kPlan});
    CHECK(parametersOf(rig.folder, "session/prompt") ==
          Json{{"sessionId", "session-1"},
               {"prompt",
                {{{"type", "text"}, {"text", "TEXT"}},
                 {{"type", "audio"}, {"mimeType", "audio/wav"}, {"data", "(data)"}}}}});
    CHECK(rig.folder.read("data") == encodeBase64(clipBytes()));
}

TEST_CASE("A program that accepts no audio gets none (F5)") {
    const std::string changes = GENERATE(
        "$on{'initialize'} = sub { answer($_[0], {protocolVersion => 1}); };",
        "$on{'initialize'} = sub { answer($_[0], {protocolVersion => 1, agentCapabilities => "
        "{promptCapabilities => {audio => JSON::PP::false}}}); };",
        "$on{'initialize'} = sub { answer($_[0], {protocolVersion => 1, agentCapabilities => "
        "{promptCapabilities => {audio => 1}}}); };",
        "$on{'initialize'} = sub { answer($_[0], {protocolVersion => 2, agentCapabilities => "
        "{promptCapabilities => {audio => JSON::PP::true}}}); };",
        "$on{'initialize'} = sub { failure($_[0], -32603, 'broken'); };",
        "print STDERR \"unknown command acp\\n\"; exit 2;", "print STDOUT \"Usage\\n\"; exit 0;",
        "close(STDOUT); sleep 100;");
    CAPTURE(changes);
    AcpRig rig(changes);
    CHECK(rig.start().end == AcpResult::End::noAudio);
    CHECK(methods(rig.folder).size() <= 1);
}

TEST_CASE("The model of the user is selected exactly, or the model gets no audio (F5)") {
    struct Case {
        std::string model;
        std::vector<std::string> options; // empty: there is no request
        std::string levels = "'low', 'medium', 'high'";
    };
    const Case expected = GENERATE(
        Case{"gemini-5", {"model=gemini-5", kPlan, kPlan}},
        Case{"gemini-4-pro-high", {"model=gemini-4-pro-high", kPlan, kPlan}}, // the value is there
        Case{"gemini-5-high", {"model=gemini-5", "thought_level=high", kPlan, kPlan}},
        Case{"gemini-5-low", {"model=gemini-5", "thought_level=low", kPlan, kPlan}},
        Case{"gemini-5-medium", {"model=gemini-5", "thought_level=Medium", kPlan, kPlan}, "'Low', 'Medium'"},
        Case{"gemini-5-xhigh", {"model=gemini-5", "thought_level=xhigh", kPlan, kPlan}, "'high', 'xhigh'"},
        Case{"gemini-5-xhigh", {"model=gemini-5", "thought_level=extra", kPlan, kPlan}, "'high', 'extra'"},
        Case{"gemini-5-xhigh", {}}, Case{"gemini-6", {}}, Case{"gemini-6-high", {}}, Case{"claude-5", {}},
        Case{"gemini", {}}, Case{"-high", {}});
    CAPTURE(expected.model, expected.levels);
    AcpRig rig("@levels = (" + expected.levels + ");");
    rig.run.model = expected.model;
    const AcpResult result = rig.start();
    if (expected.options.empty()) {
        CHECK(result.end == AcpResult::End::noAudio);
        CHECK_FALSE(rig.hasPrompt());
    } else {
        CHECK(result.end == AcpResult::End::answered);
        CHECK(result.model == expected.model);
        CHECK(setOptions(rig.folder) == expected.options);
    }
}

TEST_CASE("Without a model, the default of the program decides if the clip goes out (F5)") {
    const auto [model, hears] = GENERATE(table<std::string, bool>({{"gemini-5", true}, {"claude-5", false}}));
    CAPTURE(model);
    AcpRig rig("$value{model} = '" + model + "';");
    rig.run.model.clear();
    const AcpResult result = rig.start();
    CHECK(result.end == (hears ? AcpResult::End::answered : AcpResult::End::noAudio));
    CHECK(rig.hasPrompt() == hears);
    if (hears) {
        CHECK(result.model == "gemini-5");
        CHECK(setOptions(rig.folder) == std::vector<std::string>{kPlan, kPlan});
    }
}

TEST_CASE("An option can have groups and a different id (F5)") {
    AcpRig rig("$options = sub { return [\n"
               "{id => 'm-1', category => 'model', type => 'select', currentValue => $value{'m-1'} // 'x',\n"
               " options => [{group => 'a', name => 'A', options => [{value => 'x', name => 'X'}]},\n"
               "  {group => 'b', name => 'B', options => [{value => 'gemini-5', name => 'G'}]}]},\n"
               "option('mode', 'plan')]; };");
    rig.run.model = "gemini-5";
    CHECK(rig.start().end == AcpResult::End::answered);
    CHECK(setOptions(rig.folder) == std::vector<std::string>{"m-1=gemini-5", kPlan, kPlan});
}

TEST_CASE("If an option is missing or stays as it was, the model gets no audio (F5)") {
    const std::string changes =
        GENERATE("$on{'session/set_config_option'} = sub { failure($_[0], -32602, 'no'); };",
                 "$on{'session/set_config_option'} = "
                 "sub { answer($_[0], {configOptions => $options->()}); };",
                 "$on{'session/set_config_option'} = sub { answer($_[0], {}); };",
                 "$options = sub { return [option('model', @models)]; };", // no mode
                 "$options = sub { return [option('model', @models), option('mode', 'default')]; };",
                 "$options = sub { return 'text'; };", "$options = sub { return []; };",
                 "$on{'session/new'} = sub { answer($_[0], {sessionId => $session}); };");
    CAPTURE(changes);
    AcpRig rig(changes);
    rig.run.model = GENERATE("gemini-5", "");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::noAudio);
    CHECK(result.sessionId == "session-1");
    CHECK_FALSE(rig.hasPrompt());
}

TEST_CASE("If the program changes an option by itself before the prompt, there is no audio (F5)") {
    // In the answer to a different option, and in a message of its own.
    const std::string change =
        GENERATE("$value{model} = 'claude-5'; $old->($_[0]);", "$old->($_[0]); change('model', 'claude-5');",
                 "$value{model} = 'gemini-5'; $old->($_[0]);", "$old->($_[0]); change('model', 'gemini-5');");
    CAPTURE(change);
    AcpRig rig("my $old = $on{'session/set_config_option'};\n"
               "$on{'session/set_config_option'} = sub {\n"
               "if ($_[0]{params}{value} ne 'plan' || $plans) { $old->($_[0]); return; }\n" +
               change + " };");
    rig.run.model = GENERATE("gemini-4-neon", ""); // the default of the program is the same model
    CHECK(rig.start().end == AcpResult::End::noAudio);
    CHECK_FALSE(rig.hasPrompt());
}

TEST_CASE("If the program leaves the mode without tools, GrooveLM sets it again (F5)") {
    AcpRig rig("my $old = $on{'session/set_config_option'};\n"
               "$on{'session/set_config_option'} = sub { $old->($_[0]);\n"
               "change('mode', 'default') if $plans == 1; };\n"
               "$on{'session/prompt'} = sub { text($value{mode}); answer($_[0], {stopReason => 'end_turn'}); "
               "};");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK(result.text == "plan");
}

TEST_CASE("If the program changes the model during the answer, the result tells it (F5)") {
    const auto [model, hears] = GENERATE(table<std::string, bool>({{"gemini-5", true}, {"claude-5", false}}));
    CAPTURE(model);
    AcpRig rig("$on{'session/prompt'} = sub { change('model', '" + model +
               "'); text('{}');\n"
               "update({sessionUpdate => 'config_option_update'});\n" // not complete
               "answer($_[0], {stopReason => 'end_turn'}); };");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK(result.model == model);
    CHECK(result.usedAudio == hears);
}

TEST_CASE("Only the answer to the prompt counts as text (F5)") {
    AcpRig rig("$on{'session/new'} = sub { answer($_[0], {sessionId => $session, configOptions => "
               "$options->()}); text('early'); };\n"
               "$on{'session/prompt'} = sub {\n"
               "print STDOUT \"Warning: {\\n\\n[1,2]\\n\";\n"
               "print STDOUT '[' x 100000, \"\\n\";\n"
               "update({sessionUpdate => 'agent_thought_chunk', content => {type => 'text', text => 'a'}});\n"
               "update({sessionUpdate => 'user_message_chunk', content => {type => 'text', text => 'b'}});\n"
               "update({sessionUpdate => 'agent_message_chunk', content => {type => 'image'}});\n"
               "update({sessionUpdate => 'agent_message_chunk', content => {type => 'text', text => 'c'}}, "
               "'other');\n"
               "update({sessionUpdate => 'plan', entries => []});\n"
               "send_line({jsonrpc => '2.0', id => 999, result => {stopReason => 'refusal'}});\n"
               "text(\"yes \\x{e4}\");\n"
               "answer($_[0], {stopReason => 'end_turn'});\n};");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK(result.text == "yes \xC3\xA4");
}

TEST_CASE("The program gets no permission and no other service (F5)") {
    AcpRig rig("my $prompt;\n"
               "$on{'session/prompt'} = sub { $prompt = $_[0]; request(1, 'session/request_permission');\n"
               "request('text-id', 'fs/read_text_file');\n"
               "send_line({jsonrpc => '2.0', method => 'unknown/notification'}); };\n"
               "my $count = 0;\n"
               "$on{'answer'} = sub { if (++$count == 2) { text('fine'); answer($prompt, {stopReason => "
               "'end_turn'}); } };");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK(result.text == "fine");
    std::vector<Json> answers;
    for (const Json& message : messages(rig.folder))
        if (!message.contains("method"))
            answers.push_back(message);
    REQUIRE(answers.size() == 2);
    CHECK(answers[0] ==
          Json::parse(R"({"jsonrpc":"2.0","id":1,"result":{"outcome":{"outcome":"cancelled"}}})"));
    CHECK(answers[1]["id"] == "text-id");
    CHECK(answers[1]["error"]["code"] == -32601);
    CHECK_FALSE(answers[1].contains("result"));
}

TEST_CASE("A tool that starts stops the program at once (F5)") {
    const std::string first = GENERATE(
        "update({sessionUpdate => 'tool_call', toolCallId => 't', title => 'Read', status => 'completed'});",
        "update({sessionUpdate => 'tool_call', toolCallId => 't', title => 'Read', status => 'pending'});\n"
        "update({sessionUpdate => 'tool_call_update', toolCallId => 't', status => 'completed'});",
        "update({sessionUpdate => 'tool_call', toolCallId => 't', status => 'completed'}, 'other');",
        "update({sessionUpdate => 'tool_call', toolCallId => 't', status => 'pending'});\n"
        "update({sessionUpdate => 'tool_call_update', toolCallId => 't', status => 'in_progress'});",
        "update({sessionUpdate => 'tool_call', toolCallId => 't', status => 'in_progress'});\n"
        "update({sessionUpdate => 'tool_call_update', toolCallId => 't', status => 'failed'});");
    const bool isLate = GENERATE(true, false); // the answer is already in the pipe
    AcpRig rig("open(my $alive, '>', \"$T/alive\");\n$on{'session/prompt'} = sub {\n" + first +
               (isLate ? "" : "\ntext('{}'); answer($_[0], {stopReason => 'end_turn'});") + "\n};");
    Fifo alive(rig.folder, "alive");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.hasUsedTool);
    CHECK(result.text == "");
    CHECK(alive.waitForEnd());
}

TEST_CASE("A tool call that the program refused is not a problem (F5)") {
    AcpRig rig("$on{'session/prompt'} = sub {\n"
               "update({sessionUpdate => 'tool_call', toolCallId => 't', status => 'pending'});\n"
               "update({sessionUpdate => 'tool_call_update', toolCallId => 't', status => 'failed'});\n"
               "text('{}'); answer($_[0], {stopReason => 'end_turn'});\n};");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK_FALSE(result.hasUsedTool);
}

TEST_CASE("The errors of the protocol have their meaning (F5)") {
    struct Case {
        std::string method;
        std::string failure;
        bool needsSignIn = false;
        bool isClipRefused = false;
        std::string error = {};
    };
    const Case expected = GENERATE(
        Case{"session/new", "-32000, 'Authentication required'", true, false, "Authentication required"},
        Case{"session/set_config_option", "-32000, 'Auth'", true, false, "Auth"},
        Case{"session/prompt", "-32000, 'Auth'", true, false, "Auth"},
        Case{"session/prompt", "-32602, 'Invalid params'", false, true, "Invalid params"},
        Case{"session/new", "-32602, 'Invalid params'", false, false, "Invalid params"},
        Case{"session/prompt", "-32603, 'Internal', 'no quota'", false, false, "Internal no quota"},
        Case{"session/prompt", "-32603, 'Internal', {code => 429}", false, false, "Internal {\"code\":429}"},
        Case{"session/prompt", "-32603, ''", false, false, "The error has no text."});
    CAPTURE(expected.method, expected.failure);
    AcpRig rig("$on{'" + expected.method + "'} = sub { failure($_[0], " + expected.failure + "); };");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.needsSignIn == expected.needsSignIn);
    CHECK(result.isClipRefused == expected.isClipRefused);
    CHECK(result.error == expected.error);
}

TEST_CASE("An error never repeats the audio (F5)") {
    AcpRig rig("$on{'session/prompt'} = sub { open(my $d, '<', \"$T/data\"); my $data = <$d>;\n"
               "print STDERR \"Cannot use $data here\\n\";\n"
               "failure($_[0], -32603, \"Bad block $data.\", {block => $data}); };");
    const AcpResult result = rig.start();
    CHECK(result.error == R"(Bad block [audio]. {"block":"[audio]"})");
    const std::string data = encodeBase64(clipBytes());
    CHECK_FALSE(contains(result.child.errors, data.substr(100, 40)));
}

TEST_CASE("Only the end of a complete turn is an answer (F5)") {
    const std::string reason = GENERATE("max_tokens", "max_turn_requests", "refusal", "cancelled", "");
    AcpRig rig("$on{'session/prompt'} = sub { text('half'); answer($_[0], {stopReason => '" +
               reason + "'}); };");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.error == "The run ended with the status " + (reason.empty() ? "unknown" : reason) + ".");
}

TEST_CASE("A program that ends in the middle is a failure and never a hang (F5)") {
    const std::string method = GENERATE("session/new", "session/set_config_option", "session/prompt");
    AcpRig rig("$on{'" + method + "'} = sub { text('half'); print STDERR \"broken\\n\"; " +
               GENERATE("exit 3;", "kill 9, $$;", "close(STDOUT); sleep 100;") + " };");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::exited);
    CHECK(contains(result.child.errors, "broken"));
    CHECK_FALSE(result.isClipRefused);
}

TEST_CASE("The last line of a program that ends counts, also without a line end (F5)") {
    AcpRig rig("$on{'session/prompt'} = sub { text('{}'); print STDOUT $json->encode({jsonrpc => '2.0', "
               "id => $_[0]{id}, result => {stopReason => 'end_turn'}}); exit 0; };");
    CHECK(rig.start().end == AcpResult::End::answered);
}

TEST_CASE("A cancel tells the program and stops it with its child (F5)") {
    // Both ignore SIGTERM, so only the end of the complete group stops them.
    AcpRig rig("$SIG{TERM} = 'IGNORE';\n"
               "open(my $alive, '>', \"$T/alive\"); $alive->autoflush(1);\n"
               "if (fork() == 0) { close(STDIN); print $alive \"child\\n\"; sleep 100; exit; }\n"
               "$on{'session/prompt'} = sub { print $alive \"prompt\\n\"; };\n"
               "$on{'session/cancel'} = sub { print $alive \"cancel\\n\"; };");
    Fifo alive(rig.folder, "alive");
    AcpResult result;
    std::thread thread([&] { result = rig.start(); });
    std::vector<std::string> seen{alive.readLine(), alive.readLine()};
    std::sort(seen.begin(), seen.end());
    CHECK(seen == std::vector<std::string>{"child", "prompt"});
    rig.token.cancel();
    CHECK(alive.readLine() == "cancel");
    thread.join();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::cancelled);
    CHECK(alive.waitForEnd());
    CHECK(parametersOf(rig.folder, "session/cancel") == Json{{"sessionId", "session-1"}});
}

TEST_CASE("A cancel works at each step, also in the middle of the upload (F5)") {
    const std::string method = GENERATE("initialize", "session/new", "session/set_config_option", "upload");
    // Before the upload, the program stops to read.
    const std::string wait = "open(my $alive, '>', \"$T/alive\"); $alive->autoflush(1);\n";
    const std::string stop = "print $alive \"here\\n\"; sleep 100;";
    AcpRig rig(wait + (method == "upload"
                           ? "my $old = $on{'session/set_config_option'};\n"
                             "$on{'session/set_config_option'} = sub { $old->($_[0]);\n"
                             "if ($plans == 2) { " + stop + " } };"
                           : "$on{'" + method + "'} = sub { " + stop + " };"));
    rig.run.clip = makeClip(3'000'000);
    Fifo alive(rig.folder, "alive");
    AcpResult result;
    std::thread thread([&] { result = rig.start(); });
    CHECK(alive.readLine() == "here");
    rig.token.cancel();
    thread.join();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::cancelled);
    CHECK(alive.waitForEnd());
}

TEST_CASE("Full pipes in all directions do not block a dialogue (F5)") {
    // The program fills both output pipes before it reads the prompt, and the prompt is larger than a pipe.
    AcpRig rig("my $old = $on{'session/set_config_option'};\n"
               "$on{'session/set_config_option'} = sub { $old->($_[0]);\n"
               "return if $plans < 2;\n"
               "update({sessionUpdate => 'x', text => 'y' x 1000}) for (1 .. 1000);\n"
               "print STDERR 'z' x 1000000; };\n"
               "$on{'session/prompt'} = sub { text('w' x 1000) for (1 .. 1000);\n"
               "answer($_[0], {stopReason => 'end_turn'}); };");
    rig.run.clip = makeClip(3'750'000); // 5 MB as base64
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::answered);
    CHECK((result.text == std::string(1'000'000, 'w')));
    CHECK((rig.folder.read("data") == encodeBase64(clipBytes(3'750'000))));
}

TEST_CASE("A program without an answer, or that reads nothing, ends at the time limit (F5)") {
    const std::string changes =
        GENERATE("sleep 100;", "$on{'session/prompt'} = sub { };",
                 "my $old = $on{'session/set_config_option'};\n"
                 "$on{'session/set_config_option'} = sub { $old->($_[0]); sleep 100 if $plans == 2; };");
    AcpRig rig("open(my $alive, '>', \"$T/alive\");\n" + changes);
    rig.run.clip = makeClip(1'000'000);
    rig.run.command.limit = std::chrono::milliseconds(700);
    Fifo alive(rig.folder, "alive");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::timedOut);
    CHECK(alive.waitForEnd());
}

TEST_CASE("A program that writes without an end is stopped (F5)") {
    const std::string changes =
        GENERATE("print STDOUT 'x' x 10000 while (1);", "print STDOUT 'x' x 10000, \"\\n\" while (1);",
                 "print STDOUT \"\\n\" x 10000 while (1);",
                 "$on{'session/prompt'} = sub { text('more and more') while (1); };",
                 // It never reads the answers of GrooveLM.
                 "$on{'session/prompt'} = sub { request(1, 'session/request_permission') while (1); };");
    CAPTURE(changes);
    AcpRig rig("open(my $alive, '>', \"$T/alive\");\n" + changes);
    Fifo alive(rig.folder, "alive");
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::tooMuchOutput);
    CHECK(alive.waitForEnd());
}

TEST_CASE("A program that the system cannot start is a failure (F5)") {
    AcpRig rig;
    rig.run.command.executable = rig.folder / "none";
    const AcpResult result = rig.start();
    CHECK(result.end == AcpResult::End::failed);
    CHECK(result.child.end == End::notStarted);
    CHECK(result.child.code == ENOENT);
}
