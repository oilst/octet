#include "CompanionText.h"

namespace octet {
namespace {

std::string count(int number, const char* one, const char* many) {
    return std::to_string(number) + " " + (number == 1 ? one : many);
}

StatusLine describeServer(const CompanionState& state) {
    if (state.server.running)
        return {"Server", "Runs. GrooveLM can connect", Tone::good};
    if (state.isServedElsewhere)
        return {"Server", "Runs in the GrooveLM app", Tone::good};
    if (state.problem.empty())
        return {"Server", "Starts", Tone::busy};
    return {"Server", "Does not run", Tone::bad};
}

StatusLine describeTool(const CompanionState& state) {
    const std::string& name = state.server.toolName;
    if (!state.wasToolExamined)
        return {name, state.server.running ? "Looks for the tool" : "Not known", Tone::neutral};
    if (!state.isToolInstalled)
        return {name, "Not found", Tone::bad};
    return {name, state.toolVersion.empty() ? "Installed" : "Version " + state.toolVersion, Tone::good};
}

StatusLine describeSignIn(const CompanionState& state) {
    const std::string label = "Sign-in";
    if (!state.wasToolExamined || !state.isToolInstalled)
        return {label, "Not known", Tone::neutral};
    switch (state.server.tool.state) {
    case ConnectionState::connected:
        return {label, "Signed in", Tone::good};
    case ConnectionState::rateLimited:
        return {label, "Signed in. The plan has reached a limit", Tone::warning};
    case ConnectionState::notSignedIn:
        return {label, "Not signed in", Tone::bad};
    default:
        return {label, "Not known, because the tool has a problem", Tone::warning};
    }
}

StatusLine describeRequests(const CompanionState& state) {
    const int active = state.server.activeRequests;
    return {"Requests",
            std::to_string(active) + " active, " + std::to_string(state.server.finishedRequests) +
                " finished",
            active > 0 ? Tone::busy : Tone::neutral};
}

/// The steps for the user have the name of the button of this window. The message of the tool also goes to
/// the plugin, which has other buttons.
void addNotice(CompanionText& text, const CompanionState& state) {
    const std::string& name = state.server.toolName;
    const std::string& message = state.server.tool.message;
    const auto say = [&](const std::string& title, Tone tone, const std::string& notice) {
        text.summary = text.noticeTitle = title;
        text.tone = tone;
        text.notice = notice;
    };
    if (state.isServedElsewhere && !state.server.running)
        say("The GrooveLM app is open", Tone::good,
            "The GrooveLM app starts the agent tool itself. When you quit it, GrooveLM Companion continues.");
    else if (!state.problem.empty() && !state.server.running)
        say("The server does not run", Tone::bad, state.problem + " To try again, click Check again.");
    else if (!state.wasToolExamined)
        return;
    else if (!state.isToolInstalled)
        say(name + " is not installed", Tone::bad,
            "Install " + name + " with its command line tool agy. Then click Check again.");
    else if (state.server.tool.state == ConnectionState::notSignedIn)
        say(name + " needs a sign-in", Tone::bad,
            "Open Terminal, start agy one time and sign in. Then click Check again.");
    else if (state.server.tool.state == ConnectionState::rateLimited)
        say(name + " reached a limit", Tone::warning, message);
    else if (state.server.tool.state != ConnectionState::connected)
        say(name + " has a problem", Tone::warning, message);
}

} // namespace

CompanionText describe(const CompanionState& state) {
    CompanionText text;
    text.lines = {describeServer(state), describeTool(state), describeSignIn(state), describeRequests(state)};
    const int active = state.server.activeRequests;
    if (!state.server.running || !state.wasToolExamined) {
        text.summary = "Starts";
        text.tone = Tone::busy;
    } else if (active > 0) {
        text.summary = "Works on " + count(active, "request", "requests");
        text.tone = Tone::busy;
    } else {
        text.summary = "Ready";
        text.tone = Tone::good;
    }
    addNotice(text, state);
    return text;
}

} // namespace octet
