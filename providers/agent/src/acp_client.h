// One request with audio through the Agent Client Protocol (https://agentclientprotocol.com), version 1:
// JSON-RPC with one message in each line on stdin and stdout. The headless mode of the tool accepts only text
// (F5).
#pragma once
#include "child_process.h"
#include "octet/core/ModelProvider.h"
#include <memory>
#include <string>
#include <string_view>

namespace octet::agent {

struct AcpRun {
    /// The program starts in the folder of the command, and this folder is also the folder of the session.
    ChildCommand command;
    std::string text; // of the request, without the clip
    std::shared_ptr<const AudioClip> clip;
    std::string model; // empty: the program selects it
    /// Tells from the name of a model if it hears audio. The protocol does not tell this.
    bool (*acceptsAudio)(std::string_view model) = nullptr;
};

struct AcpResult {
    enum class End {
        answered,
        failed,
        noAudio // the program or the model does not accept audio, and got none
    };
    End end = End::failed;
    std::string text;      // of the answer. It can be empty
    std::string model;     // which got the request. The program can select a different one during the run
    std::string sessionId; // empty if there is no session. The program can keep its files after its end
    bool usedAudio = false; // the model that gave the answer hears audio
    /// What the program reported, or empty. It never has the clip.
    std::string error;
    /// The end of the program, for a failure. It is `exited` if GrooveLM ended it.
    ChildResult child;

    // The failures that GrooveLM knows. Then `error` is not important.
    bool needsSignIn = false;
    bool isClipRefused = false;
    bool hasUsedTool = false; // GrooveLM stopped the run
};

/// Returns when the program and all its child processes ended. The model must have no tools: a permission is
/// always refused, and a tool that starts stops the run. Throws std::system_error if the system has no more
/// descriptors.
AcpResult runAcp(const AcpRun&, CancelToken&);

} // namespace octet::agent
