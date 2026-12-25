// The work that all command line tools share: files, the process, limits, status and messages. A new tool is
// a subclass that knows only its arguments and its output.
#pragma once
#include "child_process.h"
#include "octet/agent/AgentTool.h"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string_view>

namespace octet::agent {

class CommandLineTool : public AgentTool {
public:
    /// If `executable` is empty, the tool looks for the program each time.
    CommandLineTool(std::string executable, AgentToolLimits);

    void refresh(CancelToken&) final;
    void forgetLimit() final;
    ConnectionStatus status() const final;
    bool isInstalled() const final;
    std::vector<ModelChoice> models() const final;
    ModelAnswer run(const ModelRequest&, CancelToken&) final;

protected:
    struct RunFiles {
        std::string schema; // empty if the request has no schema
        std::string log;
    };
    struct Output {
        std::string text;
        std::string error; // empty if the tool reports a success
        std::string model;
    };

    virtual std::string programName() const = 0;
    virtual std::vector<std::string> runArguments(const ModelRequest&, const RunFiles&) const = 0;
    virtual std::string runInput(const ModelRequest&) const = 0;
    virtual Output readOutput(std::string_view output) const = 0;
    virtual std::vector<std::string> listArguments() const = 0;
    virtual std::vector<ModelChoice> readModels(std::string_view output) const = 0;
    /// Finds out from the error text (in lower case) if the problem is the sign-in or a limit. If it is a
    /// different problem, the result is `error`.
    virtual ConnectionState readFailure(std::string_view errorText) const = 0;

private:
    std::string findExecutable() const;
    void look(CancelToken&);
    ModelAnswer runProgram(const ModelRequest&, CancelToken&);
    ConnectionStatus describeFailure(const ChildResult&, const std::string& reportedError) const;
    ConnectionStatus notInstalled() const;
    ConnectionStatus cannotStart(const std::string& reason) const;
    void setRunStatus(ConnectionStatus);

    const std::string executable_;
    const AgentToolLimits limits_;
    mutable std::mutex mutex_;
    ConnectionStatus status_;
    std::uint64_t runStatusCount_ = 0; // how often a run set the status
    struct Limit {
        ConnectionStatus status;
        std::chrono::steady_clock::time_point end;
    };
    std::optional<Limit> limit_; // that the last run reached
    bool isInstalled_ = false;
    std::vector<ModelChoice> models_;
};

/// True if the name of a model is safe as an argument. It can come from a saved session.
bool isModelName(std::string_view);

} // namespace octet::agent
