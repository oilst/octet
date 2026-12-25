#include "../../providers/agent/src/program_search.h"
#include "../../providers/agent/src/temporary_folder.h"
#include "AgentTestSupport.h"
#include "octet/agent/CompanionAddress.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

/// The state of the tool after one request, and its answer.
struct Run {
    ModelAnswer answer;
    ConnectionStatus status;
};

Run runScript(const std::string& program, const ModelRequest& request = makeRequest("Hello"),
              AgentToolLimits limits = {}) {
    const auto tool = makeAntigravityTool(program, limits);
    CancelToken token;
    Run run;
    run.answer = tool->run(request, token);
    run.status = tool->status();
    return run;
}

std::string argumentAfter(const std::vector<std::string>& arguments, const std::string& name) {
    const auto found = std::find(arguments.begin(), arguments.end(), name);
    return found == arguments.end() || found + 1 == arguments.end() ? "missing" : *(found + 1);
}

bool has(const std::vector<std::string>& list, const std::string& text) {
    return std::find(list.begin(), list.end(), text) != list.end();
}

/// Changes a variable of the environment for one test.
class Variable {
public:
    Variable(const char* name, const std::string& value) : name_(name) {
        if (const char* old = std::getenv(name))
            old_ = old;
        ::setenv(name, value.c_str(), 1);
    }
    Variable(const Variable&) = delete;
    Variable& operator=(const Variable&) = delete;
    ~Variable() {
        if (old_)
            ::setenv(name_, old_->c_str(), 1);
        else
            ::unsetenv(name_);
    }

private:
    const char* name_;
    std::optional<std::string> old_;
};

} // namespace

TEST_CASE("The tool gets the arguments, and the prompt only through stdin") {
    const TestFolder folder;
    const std::string program = folder.script("printf '%s\\n' \"$@\" > $T/arguments\n"
                                              "while [ $# -gt 1 ]; do\n"
                                              "[ \"$1\" = --json-schema ] && cat \"$2\" > $T/schema\n"
                                              "shift\ndone\ncat > $T/input\n"
                                              "pwd > $T/pwd\nls -A > $T/files\n" +
                                              printText("fine"));
    const ModelRequest request{"SYSTEM TEXT", "PROMPT with \"quotes\"\nand lines", R"({"type":"object"})",
                               "pro-3", true};
    const Run run = runScript(program, request);
    CHECK(run.answer.error == "");
    CHECK(run.answer.text == "fine");
    CHECK(run.answer.model == "pro-3");
    CHECK(run.status == ConnectionStatus{ConnectionState::connected, {}});

    const auto arguments = folder.lines("arguments");
    CHECK(argumentAfter(arguments, "--input-format") == "stream-json");
    CHECK(argumentAfter(arguments, "--output-format") == "stream-json");
    CHECK(argumentAfter(arguments, "--print-timeout") == "150s");
    CHECK(argumentAfter(arguments, "--mode") == "plan");
    CHECK(argumentAfter(arguments, "--model") == "pro-3");
    CHECK_FALSE(has(arguments, "--effort")); // the tool refuses it together with a model
    CHECK(has(arguments, "--sandbox"));
    CHECK(has(arguments, "--disable-slash-commands"));
    CHECK_FALSE(has(arguments, "-p"));
    CHECK_FALSE(has(arguments, "--dangerously-skip-permissions"));
    CHECK_FALSE(contains(folder.read("arguments"), "PROMPT"));
    CHECK_FALSE(contains(folder.read("arguments"), "SYSTEM"));
    const Json settings = Json::parse(argumentAfter(arguments, "--settings"));
    CHECK(settings["permissions"]["deny"] ==
          Json({"read_file(*)", "write_file(*)", "read_url(*)", "execute_url(*)", "download_url(*)",
                "command(*)", "mcp(*)"}));
    CHECK(folder.read("schema") == request.schema);

    CHECK(folder.lines("input").size() == 1);
    const Json input = Json::parse(folder.read("input"));
    CHECK(input["event"] == "user");
    const std::string content = input["message"]["content"];
    CHECK(content.starts_with("SYSTEM TEXT\n\n"));
    CHECK(contains(content, "not use other tools"));
    CHECK(contains(content, "function for the final answer")); // the tool needs it for a schema
    CHECK(content.ends_with(request.prompt));

    CHECK(folder.read("files") == ""); // an empty folder
    CHECK_FALSE(std::filesystem::exists(folder.lines("pwd").at(0)));
}

TEST_CASE("The tool gets no arguments for a model and a schema that the request does not have") {
    const TestFolder folder;
    const std::string program = folder.script("printf '%s\\n' \"$@\" > $T/arguments\n" + printText("fine"));
    ModelRequest request = makeRequest("Hello");
    request.isSimple = GENERATE(true, false);
    CHECK(runScript(program, request).answer.text == "fine");
    const auto arguments = folder.lines("arguments");
    CHECK_FALSE(has(arguments, "--model"));
    CHECK_FALSE(has(arguments, "--json-schema"));
    CHECK_FALSE(has(arguments, "--effort"));
}

TEST_CASE("The name of a model cannot be a different argument") {
    const TestFolder folder;
    const std::string program = folder.script("touch $T/started\n" + printText("fine"));
    ModelRequest request = makeRequest("Hello");
    request.model = GENERATE(as<std::string>(), "--dangerously-skip-permissions", "a b", "a\nb");
    CHECK(contains(runScript(program, request).answer.error, "name of the model is not valid"));
    CHECK_FALSE(std::filesystem::exists(folder / "started"));
}

TEST_CASE("The tool reads the different forms of a result") {
    const TestFolder folder;
    std::string output, text, model;
    SECTION("the structured output is better than the response") {
        output = printResult({{"status", "SUCCESS"}, {"response", "no"}, {"structured_output", {{"a", 1}}}});
        text = R"({"a":1})";
    }
    SECTION("an empty structured output does not count") {
        output = printResult({{"status", "SUCCESS"}, {"response", "yes"}, {"structured_output", nullptr}});
        text = "yes";
    }
    SECTION("the members are at the top level") {
        output = R"(printf '%s\n' '{"event":"result","status":"SUCCESS","response":"top"}')";
        text = "top";
    }
    SECTION("there are other events and lines that are not JSON") {
        output = R"(printf '%s\n' 'Warning: {' '' '[1,2]' '{"event":"init","model":"flash"}' )"
                 R"('{"event":"step_update","result":7}')"
                 "\n" +
                 printText("last");
        text = "last";
        model = "flash";
    }
    SECTION("the last line has no line end") {
        output = R"(printf '%s' '{"event":"result","result":{"status":"SUCCESS","response":"open"}}')";
        text = "open";
    }
    const Run run = runScript(folder.script(output));
    CHECK(run.answer.error == "");
    CHECK(run.answer.text == text);
    CHECK(run.answer.model == model);
}

TEST_CASE("A failure of the tool becomes a state and a message") {
    const TestFolder folder;
    std::string code, message;
    ConnectionState state = ConnectionState::error;
    SECTION("no sign-in, on stderr") {
        code = "echo 'Error: Authentication required' >&2; exit 1";
        state = ConnectionState::notSignedIn;
        message = "Open Terminal, start agy one time and sign in.";
    }
    SECTION("no sign-in, in the result") {
        code = printResult({{"status", "ERROR"}, {"error", "authentication required"}});
        state = ConnectionState::notSignedIn;
        message = "needs a sign-in";
    }
    SECTION("a limit of the plan") {
        code = GENERATE("echo 'RESOURCE_EXHAUSTED' >&2; exit 1", "echo 'HTTP 429' >&2; exit 1",
                        "echo 'Rate limit' >&2; exit 1", "echo 'your Quota' >&2; exit 1",
                        "echo 'AGY_ERROR: {\"code\":429}' >&2; exit 3", "printf 429 >&2; exit 1",
                        "echo 'request 1429 has the code 429.' >&2; exit 1");
        state = ConnectionState::rateLimited;
        message = "limit of your plan";
    }
    SECTION("a different number that contains 429") {
        code = GENERATE(
            R"(echo 'AGY_ERROR: {"status":"INTERNAL","code":500,"error_id":"7f14291c"}' >&2; exit 3)",
            "echo 'pid 4290' >&2; exit 1", "echo 'x429' >&2; exit 1", "echo '1429' >&2; exit 1");
        message = "did not complete the request.";
    }
    SECTION("an error with members") {
        code = printResult({{"status", "ERROR"}, {"error", {{"message", "The disk is full."}}}});
        message = "It reported: The disk is full.";
    }
    SECTION("a status without an error text") {
        code = printResult({{"status", "INTERRUPTED"}, {"response", "half"}});
        message = "INTERRUPTED";
    }
    SECTION("a bad exit code after a good result") {
        code = printText("half") + "\necho 'broken' >&2; exit 3";
        message = "It reported: broken";
    }
    SECTION("a signal") {
        code = "kill -KILL $$";
        message = "did not complete the request.";
    }
    SECTION("a long error text") {
        code = "head -c 200000 /dev/zero | tr '\\0' x >&2; echo ' the end' >&2; exit 1";
        message = "x the end";
    }
    const Run run = runScript(folder.script(code));
    CHECK(run.answer.text == "");
    CHECK(contains(run.answer.error, message));
    CHECK(run.answer.error.size() < 600);
    CHECK(run.status == ConnectionStatus{state, run.answer.error});
}

TEST_CASE("An empty answer is an error of the request, not of the connection") {
    const TestFolder folder;
    const Run run = runScript(folder.script(GENERATE(as<std::string>(), "exit 0", printText(""))));
    CHECK(contains(run.answer.error, "empty answer"));
    CHECK(run.status.state == ConnectionState::connected);
}

TEST_CASE("Full pipes in all directions do not block the tool") {
    const TestFolder folder;
    // The script fills both pipes before it reads its input, and the input is larger than a pipe.
    const std::string program = folder.script("head -c 1000000 /dev/zero | tr '\\0' x\necho\n"
                                              "head -c 1000000 /dev/zero | tr '\\0' y >&2\n"
                                              "cat > $T/input\n" +
                                              printText("fine"));
    const Run run = runScript(program, makeRequest(std::string(400'000, 'p')));
    CHECK(run.answer.error == "");
    CHECK(run.answer.text == "fine");
    CHECK(folder.read("input").size() > 400'000);
}

TEST_CASE("A tool that does not read its input is not a problem") {
    const TestFolder folder;
    const std::string program = folder.script("exec 0<&-\n" + printText("fine"));
    const Run run = runScript(program, makeRequest(std::string(400'000, 'p')));
    CHECK(run.answer.text == "fine");
}

TEST_CASE("The tool stops a program that writes without an end") {
    const TestFolder folder;
    Fifo alive(folder, "alive");
    const Run run = runScript(folder.script("exec 9> $T/alive\nyes"));
    CHECK(contains(run.answer.error, "too long"));
    CHECK(alive.waitForEnd());
}

TEST_CASE("The tool stops a program that does not end in time") {
    const TestFolder folder;
    const Fifo never(folder, "never");
    AgentToolLimits limits;
    limits.run = std::chrono::milliseconds(20);
    limits.look = std::chrono::milliseconds(20);
    const std::string wait = "read line < $T/never";
    const std::string program = folder.script(wait, wait);
    CHECK(contains(runScript(program, makeRequest("Hello"), limits).answer.error, "in time"));

    const auto tool = makeAntigravityTool(program, limits);
    CancelToken token;
    tool->refresh(token);
    CHECK(contains(tool->status().message, "in time"));
}

TEST_CASE("A cancel stops the program and its child, also if they ignore SIGTERM") {
    const TestFolder folder;
    Fifo alive(folder, "alive");
    const Fifo never(folder, "never");
    const std::string child = "(trap '' TERM; echo child >&9; read line < $T/never) &\n";
    const std::string leader = GENERATE("", "trap '' TERM\n");
    const std::string program = folder.script("exec 9> $T/alive\n" + leader + child + "wait\nwait");
    const auto tool = makeAntigravityTool(program);
    CancelToken token;
    ModelAnswer answer;
    std::thread thread([&] { answer = tool->run(makeRequest("Hello"), token); });
    CHECK(alive.readLine() == "child");
    token.cancel();
    thread.join();
    CHECK(answer.error == "The request was cancelled.");
    CHECK(tool->status() == ConnectionStatus{}); // a cancel does not change the status
    CHECK(alive.waitForEnd());
}

TEST_CASE("A child that stays after the end of the program does not delay the answer") {
    const TestFolder folder;
    Fifo alive(folder, "alive");
    const Fifo never(folder, "never");
    const Run run = runScript(
        folder.script("exec 9> $T/alive\n(trap '' TERM; read line < $T/never) &\n" + printText("fine")));
    CHECK(run.answer.text == "fine");
    CHECK(alive.waitForEnd());
}

TEST_CASE("A cancelled token does not start the program") {
    const TestFolder folder;
    const auto tool = makeAntigravityTool(folder.script("touch $T/started", "touch $T/started"));
    CancelToken token;
    token.cancel();
    CHECK(tool->run(makeRequest("Hello"), token).error == "The request was cancelled.");
    tool->refresh(token);
    CHECK_FALSE(std::filesystem::exists(folder / "started"));
}

TEST_CASE("A look at the tool finds its models") {
    const TestFolder folder;
    const auto tool = makeAntigravityTool(folder.script(
        "exit 1", "printf 'Available models:\\n\\npro-3   Pro 3 (High)\\r\\n  flash\\n--bad  Bad\\n'"));
    CHECK(tool->name() == "Antigravity");
    CHECK(tool->status() == ConnectionStatus{});
    CHECK_FALSE(tool->isInstalled());
    CancelToken token;
    tool->refresh(token);
    CHECK(tool->status() == ConnectionStatus{ConnectionState::connected, {}});
    CHECK(tool->isInstalled());
    CHECK(tool->models() == std::vector<ModelChoice>{{"pro-3", "Pro 3 (High)"}, {"flash", "flash"}});
}

TEST_CASE("A look at the tool finds that there is no sign-in") {
    const TestFolder folder;
    const std::string program = folder.script("exit 1", "echo 'authentication required' >&2; exit 1");
    const auto tool = makeAntigravityTool(program);
    CancelToken token;
    tool->refresh(token);
    CHECK(tool->status().state == ConnectionState::notSignedIn);
    CHECK(tool->isInstalled());
    CHECK(tool->models().empty());
}

TEST_CASE("A look does not hide the problem of a run that ended after its start") {
    const TestFolder folder;
    Fifo events(folder, "events");
    ::mkfifo((folder / "gate").c_str(), 0600);
    const auto tool = makeAntigravityTool(
        folder.script("echo 'authentication required' >&2; exit 1",
                      "echo looking > $T/events\nread line < $T/gate\necho 'flash  Flash'"));
    CancelToken lookToken, runToken;
    std::thread thread([&] { tool->refresh(lookToken); });
    CHECK(events.readLine() == "looking");
    tool->run(makeRequest("Hello"), runToken);
    std::ofstream(folder / "gate") << "go\n";
    thread.join();
    CHECK(tool->status().state == ConnectionState::notSignedIn);
    CHECK(tool->models().size() == 1);
}

TEST_CASE("A good look does not end the limit that a run reached (M8)") {
    const TestFolder folder;
    const std::string list = "echo 'flash  Flash'";
    const std::string limit = "echo 'quota exceeded' >&2; exit 1";
    const std::string program = folder.script(limit, list);
    CancelToken token;
    SECTION("before the end of its time") {
        const auto tool = makeAntigravityTool(program);
        tool->run(makeRequest("Hello"), token);
        const ConnectionStatus problem = tool->status();
        CHECK(problem.state == ConnectionState::rateLimited);
        tool->refresh(token);
        CHECK(tool->status() == problem);
        CHECK(tool->models().size() == 1);
        SECTION("a good run ends it") {
            folder.script(printText("fine"), list);
            tool->run(makeRequest("Hello"), token);
            CHECK(tool->status().state == ConnectionState::connected);
            tool->refresh(token);
            CHECK(tool->status().state == ConnectionState::connected);
        }
        SECTION("the user ends it with a check") {
            tool->forgetLimit();
            CHECK(tool->status() == problem);
            tool->refresh(token);
            CHECK(tool->status().state == ConnectionState::connected);
        }
        SECTION("a look can find a different problem") {
            folder.script(limit, "echo 'authentication required' >&2; exit 1");
            tool->refresh(token);
            CHECK(tool->status().state == ConnectionState::notSignedIn);
        }
    }
    SECTION("after the end of its time") {
        AgentToolLimits limits;
        limits.limitHold = std::chrono::milliseconds(0);
        const auto tool = makeAntigravityTool(program, limits);
        tool->run(makeRequest("Hello"), token);
        CHECK(tool->status().state == ConnectionState::rateLimited);
        tool->refresh(token);
        CHECK(tool->status().state == ConnectionState::connected);
    }
}

TEST_CASE("A tool that is not installed gives a message") {
    const TestFolder folder;
    const auto tool = makeAntigravityTool(folder / "agy");
    CancelToken token;
    tool->refresh(token);
    CHECK(tool->status().state == ConnectionState::notConnected);
    CHECK(contains(tool->status().message, "Antigravity is not installed."));
    CHECK_FALSE(tool->isInstalled());
    CHECK(contains(tool->run(makeRequest("Hello"), token).error, "is not installed"));
}

TEST_CASE("A program that the system cannot start gives a message") {
    const TestFolder folder;
    const std::string program = folder.script("");
    std::ofstream(program) << "#!/tmp/there-is-no-such-program\n";
    const Run run = runScript(program);
    CHECK(contains(run.answer.error, "cannot start Antigravity"));
    CHECK(run.status.state == ConnectionState::error);
}

TEST_CASE("The tool gets the environment without keys, and with the folders of tools") {
    const TestFolder folder;
    const Variable claudeKey("ANTHROPIC_API_KEY", "not-a-real-key");
    const Variable geminiKey("GEMINI_API_KEY", "not-a-real-key");
    const Variable googleKey("GOOGLE_API_KEY", "not-a-real-key");
    const Variable signIn("AGY_ADC_AUTH", "stays");
    const Variable library("DYLD_OCTET_TEST", "1");
    const Variable other("OCTET_TEST", "stays");
    const Variable path("PATH", "/usr/bin:relative:/bin");
    const std::string program = folder.script("/usr/bin/env > $T/environment\n" + printText("fine"));
    CHECK(runScript(program).answer.text == "fine");
    const std::string environment = folder.read("environment");
    CHECK_FALSE(contains(environment, "not-a-real-key"));
    CHECK(contains(environment, "AGY_ADC_AUTH=stays"));
    CHECK(contains(environment, "OCTET_TEST=stays"));
    CHECK(contains(environment, "/.local/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin"));
    CHECK_FALSE(contains(environment, "relative"));

    // macOS removes DYLD_ variables before a shell script sees them, so look at the list itself.
    for (const std::string& entry : agent::childEnvironment())
        CHECK_FALSE(entry.starts_with("DYLD_"));
}

TEST_CASE("The folder of a run has a clear name, and nothing of it stays") {
    const TestFolder folder;
    const Variable parent("TMPDIR", folder / "");
    const std::string program = folder.script("pwd > $T/pwd\n" + printText("fine"));
    CHECK(runScript(program).answer.text == "fine");
    CHECK(contains(folder.lines("pwd").at(0), "/octet-companion-" + std::to_string(::getpid()) + "-"));
    for (const auto& entry : std::filesystem::directory_iterator(folder / ""))
        CHECK_FALSE(contains(entry.path().filename().string(), "octet-companion-"));
}

TEST_CASE("Only the folders of a companion that does not run are removed") {
    const TestFolder folder;
    const auto make = [&](const std::string& name) {
        std::filesystem::create_directories(folder / (name + "/work"));
        std::ofstream(folder / (name + "/work/file")) << "x";
        return folder / name;
    };
    // The system has no process with this number.
    const std::string old = make("octet-companion-99999999-abcdef");
    const std::string elsewhere = make("elsewhere");
    const std::string link = folder / "octet-companion-99999999-linked";
    std::filesystem::create_directory_symlink(elsewhere, link);
    const std::string file = folder / "octet-companion-99999999-a-file";
    std::ofstream(file) << "x";
    const std::vector<std::string> others = {
        make("octet-companion-" + std::to_string(::getpid()) + "-abcdef"),
        make("octet-abcdef"),
        make("octet-companion-99999999"),
        make("octet-companion-99999999-abcdefg"),
        make("octet-companion-0-abcdef"),
        make("octet-companion--5-abcdef"),
        make("octet-companion-99999999999999-abcdef"),
        make("my-octet-companion-99999999-abcdef")};

    agent::removeOldFolders(folder / "");
    CHECK_FALSE(std::filesystem::exists(old));
    for (const std::string& other : others)
        CHECK(std::filesystem::exists(other + "/work/file"));
    CHECK(std::filesystem::exists(link + "/work/file"));
    CHECK(std::filesystem::exists(file));
    agent::removeOldFolders(folder / "there-is-no-such-folder"); // does nothing
}

TEST_CASE("Octet finds an installed tool without a start of the tool") {
    const TestFolder folder;
    folder.script("touch $T/started", "touch $T/started");
    const Variable path("PATH", folder / "");
    const std::string found = findInstalledAgentTool(); // the computer can have a real one also
    CHECK(found.ends_with("/agy"));
    CHECK_FALSE(std::filesystem::exists(folder / "started"));
}

TEST_CASE("The default socket does not depend on HOME") {
    const std::string normal = defaultCompanionSocket();
    const Variable home("HOME", "/tmp/sandbox");
    CHECK(defaultCompanionSocket() == normal);
    CHECK(normal.ends_with("/Library/Application Support/Octet/companion.sock"));
}
