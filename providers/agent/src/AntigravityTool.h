// The Antigravity command line tool, version 1.5, in its headless mode. A request with audio uses its server
// for the Agent Client Protocol, because the headless mode accepts only text (F5).
#pragma once
#include "CommandLineTool.h"

namespace octet::agent {

inline constexpr const char* kAntigravityProgram = "agy";

class AntigravityTool final : public CommandLineTool {
public:
    using CommandLineTool::CommandLineTool;
    std::string name() const override;

protected:
    std::string programName() const override { return kAntigravityProgram; }
    std::vector<std::string> runArguments(const ModelRequest&, const RunFiles&) const override;
    std::string runInput(const ModelRequest&) const override;
    std::optional<AudioRun> audioRun(const ModelRequest&, const RunFiles&) const override;
    std::vector<std::string> cleanArguments(const std::string& sessionId) const override;
    Output readOutput(std::string_view output) const override;
    std::vector<std::string> listArguments() const override { return {"models"}; }
    std::vector<ModelChoice> readModels(std::string_view output) const override;
    ConnectionState readFailure(std::string_view errorText) const override;
};

} // namespace octet::agent
