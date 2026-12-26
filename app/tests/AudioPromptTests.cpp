// The way of an audio file from the processor to the model (F5): the permission, the choice of the user for
// one file, and the ability of the model.
#include "AudioTestFiles.h"
#include "ShellTestSupport.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;

namespace {

/// A track without a prompt and with a clip. The model "fake-model" gets the requests.
struct PromptHost : AudioFiles, FakeConnection, Host {
    PromptHost() : Host(juce::AudioProcessor::wrapperType_VST3, FakeConnection::connection) {
        setState(saveSession(makeNewSession("csound")));
        id = session().tracks[0].id;
        loadFile();
    }
    void loadFile() {
        AudioSource source;
        source.path = tone("a secret name.wav", 1.0);
        source.name = "a secret name.wav";
        processor->startAudio(id, source, true);
        REQUIRE(runUntil([&] { return !audio().needsMeasure; }));
        REQUIRE(audio().clip != nullptr);
    }
    TrackAudio audio() {
        TrackAudio copy;
        processor->gate().edit([&](SessionController& c) { copy = *c.audio(id); });
        return copy;
    }
    void setModel(AudioInput input) { agent->setModels({{"fake-model", "Fake Model", true, false, input}}); }
    /// The request that the next Generate sends.
    ModelRequest generate() {
        const auto before = agent->requests().size();
        processor->generate(id);
        REQUIRE(agent->waitForRequests(before + 1));
        return agent->lastRequest();
    }

    std::uint64_t id = 0;
};

} // namespace

TEST_CASE("The audio goes to the model only with the permission and if the model can hear it (F5)") {
    PromptHost host;
    const auto input = GENERATE(AudioInput::none, AudioInput::unknown, AudioInput::supported);
    const bool isPermitted = GENERATE(false, true);
    const bool isRefused = GENERATE(false, true);
    CAPTURE(static_cast<int>(input), isPermitted, isRefused);
    host.setModel(input);
    if (isPermitted)
        REQUIRE(host.connection->permitAudio(isAnyView));
    if (isRefused)
        host.processor->gate().edit([&](SessionController& c) { c.refuseAudioUpload(host.id); });
    const auto request = host.generate();
    CHECK(request.prompt.find("THE AUDIO CLIP.") != std::string::npos); // the values always go
    CHECK(request.prompt.find("secret") == std::string::npos);
    CHECK((request.clip != nullptr) == (isPermitted && !isRefused && input != AudioInput::none));
    if (request.clip != nullptr)
        CHECK(request.clip == host.audio().clip);
}

TEST_CASE("The next file can go to the model again after \"Only measured values\" (F5)") {
    PromptHost host;
    host.setModel(AudioInput::supported);
    REQUIRE(host.connection->permitAudio(isAnyView));
    host.processor->gate().edit([&](SessionController& c) { c.refuseAudioUpload(host.id); });
    CHECK(host.generate().clip == nullptr);
    host.loadFile();
    CHECK(host.generate().clip != nullptr);
}

TEST_CASE("The connection at the moment of Generate decides about the audio (F5)") {
    PromptHost host;
    REQUIRE(host.connection->permitAudio(isAnyView));
    host.setModel(AudioInput::supported);
    CHECK(host.generate().clip != nullptr);
    host.setModel(AudioInput::none); // without a message to the processor
    CHECK(host.generate().clip == nullptr);
    host.setModel(AudioInput::supported);
    host.connection->chooseModel("a model that is not in the list"); // GrooveLM does not know its ability
    const auto request = host.generate();
    CHECK(request.model == "a model that is not in the list");
    CHECK(request.clip == nullptr);
    host.agent->setModels({}); // no server for the agent tool
    CHECK(host.generate().clip == nullptr);
}

TEST_CASE("Without a file, the permission changes nothing (F5)") {
    PromptHost host;
    host.setModel(AudioInput::supported);
    REQUIRE(host.connection->permitAudio(isAnyView));
    host.processor->gate().edit([&](SessionController& c) { c.removeAudio(host.id); });
    host.processor->editSession([&](SessionController& c) { c.setPrompt(host.id, "a bass"); });
    CHECK(host.generate().clip == nullptr);
    host.processor->generate(12345); // no such track
    CHECK(host.agent->requests().size() == 1);
}
