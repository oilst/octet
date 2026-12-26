// The work that all command line tools share: files, the process, limits, status and messages. A new tool is
// a subclass that knows only its arguments and its output.
#pragma once
#include "acp_client.h"
#include "child_process.h"
#include "octet/agent/AgentTool.h"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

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
    /// A request with audio through the Agent Client Protocol (F5).
    struct AudioRun {
        AcpRun run; // without the executable, the environment, the folder and the limit
        /// Relative paths and texts. They are the only files in the folder of the run.
        std::vector<std::pair<std::string, std::string>> files;
    };

    virtual std::string programName() const = 0;
    virtual std::vector<std::string> runArguments(const ModelRequest&, const RunFiles&) const = 0;
    virtual std::string runInput(const ModelRequest&) const = 0;
    /// Empty if the model or the tool accepts no audio. The headless way then does the request without it.
    /// The request has a clip.
    virtual std::optional<AudioRun> audioRun(const ModelRequest&, const RunFiles&) const {
        return std::nullopt;
    }
    /// Deletes the files that the tool keeps after such a run. The id has only letters, digits and "-", and
    /// it does not start with "-".
    virtual std::vector<std::string> cleanArguments(const std::string& /*sessionId*/) const { return {}; }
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
    /// Empty if the tool did not take the audio.
    std::optional<ModelAnswer> runWithAudio(const ModelRequest&, AudioRun, CancelToken&);
    ModelAnswer finishAudioRun(const ModelRequest&, AcpResult);
    void deleteConversation(const std::string& executable, const std::string& folder,
                            const std::string& sessionId, CancelToken&) const;
    ModelAnswer fail(const ModelRequest&, ConnectionStatus);
    ConnectionStatus describeFailure(const ChildResult&, const std::string& reportedError) const;
    ConnectionStatus notInstalled() const;
    ConnectionStatus notSignedIn() const;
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
/// True if the id of a conversation is safe as an argument.
bool isConversationId(std::string_view);

} // namespace octet::agent
