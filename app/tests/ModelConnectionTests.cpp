// The choice of the provider, the key and the state (M4 to M8, Q8), without a keychain or a network.
#include "FakeConnection.h"
#include "FileSizeLimit.h"
#include "ShellTestSupport.h"
#include <catch2/generators/catch_generators.hpp>

using namespace octet;
using namespace octet::test;
using Route = ModelConnection::Route;

namespace {

/// Waits for the thread of the connection. False after 20 seconds.
template <typename Condition> bool waitFor(ModelConnection& connection, Condition condition) {
    return runUntil([&] { return condition(connection.view()); });
}

ConnectionState stateOf(const ModelConnection::View& view) {
    return view.status.state;
}

const ModelConnection::KeyView& keyOf(const ModelConnection::View& view, Route route) {
    return view.keys.at(route);
}

/// Waits until the keychain finished this number of tasks for the route.
bool waitForKey(ModelConnection& connection, Route route, int finishedTasks = 1) {
    return waitFor(connection,
                   [&](const auto& view) { return keyOf(view, route).finishedTasks == finishedTasks; });
}

/// One API route of a fake connection.
struct ApiUnderTest {
    Route route;
    std::string goodKey;
    FakeKeyStore& keys;
    FakeKeyStore& otherKeys;
};
ApiUnderTest pickApi(FakeConnection& fake) {
    if (GENERATE(true, false))
        return {Route::claudeApi, FakeApi::kGoodKey, *fake.keys, *fake.routerKeys};
    return {Route::openRouter, FakeRouter::kGoodKey, *fake.routerKeys, *fake.keys};
}

} // namespace

TEST_CASE("Before the first-run screen, no provider can get a text (M4, Q8)") {
    FakeConnection fake(false);
    const ModelConnection::Watcher watcher(*fake.connection);
    CHECK_FALSE(fake.connection->view().isSetUp);
    CHECK(fake.connection->provider() == nullptr);
    fake.connection->checkNow();
    fake.connection->chooseRoute(Route::none);
    CHECK(fake.connection->view().isSetUp);
    CHECK(fake.connection->provider() == nullptr);
    runMessages(0.1);
    CHECK(fake.keys->reads() == 0); // macOS could ask for a permission that nobody expects
    CHECK(fake.routerKeys->reads() == 0);
    CHECK(fake.api->requests() == 0);
    CHECK(fake.router->looks() == 0);
}

TEST_CASE("The choice stays for the next start and never has the key (M4, M5, M6)") {
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    fake.connection->chooseRoute(api.route);
    const auto models = fake.connection->view().models;
    REQUIRE(models.size() > 1);
    CHECK(fake.connection->view().model == models[0].id);
    const auto before = fake.connection->choiceRevision();
    fake.connection->chooseModel(models[1].id);
    CHECK(fake.connection->choiceRevision() > before);
    fake.connection->saveKey(api.route, " " + api.goodKey + "\n");
    REQUIRE(waitForKey(*fake.connection, api.route));
    CHECK(api.keys.key() == api.goodKey);
    CHECK(api.otherKeys.key().empty());

    CHECK_FALSE(fake.parts.settingsFile.loadFileAsString().contains(juce::String(api.goodKey)));
    ModelConnection next(fake.parts);
    CHECK(next.view().isSetUp);
    CHECK(next.view().route == api.route);
    CHECK(next.view().model == models[1].id);
}

TEST_CASE("Each route keeps its own model (M6)") {
    FakeConnection fake(false);
    auto& connection = *fake.connection;
    connection.chooseRoute(Route::claudeApi);
    connection.chooseModel("model-a");
    connection.chooseRoute(Route::openRouter);
    CHECK(connection.view().model == "anthropic/claude-opus-5.6");
    connection.chooseModel("company/model-b");
    connection.chooseRoute(Route::claudeApi);
    CHECK(connection.view().model == "model-a");
    connection.chooseRoute(Route::openRouter);
    CHECK(connection.view().model == "company/model-b");
    CHECK(connection.provider() == fake.router);
}

TEST_CASE("A settings file of the version before is good") {
    FakeConnection fake(false);
    REQUIRE(fake.parts.settingsFile.create().wasOk());
    fake.parts.settingsFile.replaceWithText(
        R"({"setUp":true,"provider":"claude-api","models":{"claude-api":"claude-sonnet-5-6"}})");
    const ModelConnection next(fake.parts);
    CHECK(next.view().isSetUp);
    CHECK(next.view().route == Route::claudeApi);
    CHECK(next.view().model == "claude-sonnet-5-6");
}

TEST_CASE("A settings file with an error counts as no file") {
    FakeConnection fake(false);
    REQUIRE(fake.parts.settingsFile.create().wasOk());
    for (const char* text : {"", "no JSON", "[1]", R"({"setUp":"yes","provider":7,"models":[1]})", "{"}) {
        CAPTURE(text);
        fake.parts.settingsFile.replaceWithText(text);
        const ModelConnection next(fake.parts);
        CHECK(next.view().route == Route::none);
    }
}

TEST_CASE("On a full disk, the old settings file stays") {
    FakeConnection fake;
    fake.connection->chooseRoute(Route::claudeApi);
    REQUIRE(fake.connection->permitAudio(isAnyView));
    const auto old = fake.parts.settingsFile.loadFileAsString();
    {
        const FileSizeLimit limit(20);
        fake.connection->chooseModel("model-a");
    }
    CHECK(fake.connection->view().model == "model-a"); // until the program ends
    CHECK(fake.parts.settingsFile.loadFileAsString() == old);
    const ModelConnection next(fake.parts);
    CHECK(next.view().isSetUp);
    CHECK(next.mayUploadAudio());
}

TEST_CASE("The permission to send audio is for all routes and all programs, and it stays (F5)") {
    FakeConnection fake;
    ModelConnection other(fake.partsOfOtherProgram());
    CHECK_FALSE(fake.connection->mayUploadAudio());
    const auto choice = fake.connection->choiceRevision();
    CHECK(fake.connection->permitAudio(isAnyView));
    CHECK(fake.connection->mayUploadAudio());
    CHECK(fake.connection->choiceRevision() == choice);
    CHECK(runUntil([&] { return other.mayUploadAudio(); }));
    other.chooseRoute(Route::openRouter); // it writes the file again
    CHECK(other.view().route == Route::openRouter);
    CHECK(waitFor(*fake.connection, [](const auto& view) { return view.route == Route::openRouter; }));
    CHECK(fake.connection->mayUploadAudio());
    fake.connection->saveKey(Route::openRouter, FakeRouter::kGoodKey);
    REQUIRE(waitForKey(*fake.connection, Route::openRouter));
    CHECK(ModelConnection(fake.parts).mayUploadAudio());
}

TEST_CASE("The permission keeps a choice that a different program stored a moment ago (F5)") {
    FakeConnection fake;
    ModelConnection other(fake.partsOfOtherProgram());
    other.chooseRoute(Route::claudeApi);
    other.chooseModel("model-a");
    // The user did not hear about this provider.
    CHECK_FALSE(fake.connection->permitAudio([](const auto& view) { return view.route == Route::agent; }));
    CHECK_FALSE(fake.connection->mayUploadAudio());
    CHECK(fake.connection->permitAudio([](const auto& view) { return view.model == "model-a"; }));
    const ModelConnection next(fake.parts);
    CHECK(next.view().route == Route::claudeApi);
    CHECK(next.view().model == "model-a");
    CHECK(next.mayUploadAudio());
}

TEST_CASE("Only the value true in the settings file is a permission to send audio (F5)") {
    FakeConnection fake(false);
    REQUIRE(fake.parts.settingsFile.create().wasOk());
    const auto isPermittedBy = [&](const juce::String& text) {
        fake.parts.settingsFile.replaceWithText(text);
        return ModelConnection(fake.parts).mayUploadAudio();
    };
    CHECK_FALSE(isPermittedBy(R"({"setUp":true,"provider":"claude-api","models":{}})")); // an older GrooveLM
    CHECK_FALSE(isPermittedBy(R"({"setUp":true,"isAudioPermitted":false})"));
    CHECK_FALSE(isPermittedBy(R"({"setUp":true,"isAudioPermitted":"yes"})"));
    CHECK_FALSE(isPermittedBy(R"({"setUp":true,"isAudioPermitted":1})"));
    CHECK_FALSE(isPermittedBy(R"({"setUp":true,"isAudioPermitted":true)")); // damaged
    CHECK(isPermittedBy(R"({"setUp":true,"isAudioPermitted":true})"));
}

TEST_CASE("After an older GrooveLM writes the settings, GrooveLM asks again before it sends audio (F5)") {
    FakeConnection fake;
    CHECK(fake.connection->permitAudio(isAnyView));
    fake.parts.settingsFile.replaceWithText(R"({"setUp":true,"provider":"openrouter","models":{}})");
    CHECK(waitFor(*fake.connection, [](const auto& view) { return view.route == Route::openRouter; }));
    CHECK_FALSE(fake.connection->mayUploadAudio());
}

TEST_CASE("The view tells if the selected model accepts audio (F5)") {
    FakeConnection fake;
    CHECK(fake.connection->view().audioInput() == AudioInput::none);
    fake.agent->setModels({{"a", "A", true, false, AudioInput::supported},
                           {"", "Default", true, false, AudioInput::unknown}});
    fake.connection->chooseModel("a");
    CHECK(fake.connection->view().audioInput() == AudioInput::supported);
    fake.connection->chooseModel(""); // the tool selects the model
    CHECK(fake.connection->view().audioInput() == AudioInput::unknown);
    fake.connection->chooseModel("b");
    CHECK_FALSE(fake.connection->view().audioInput());
    fake.connection->chooseRoute(Route::none);
    CHECK_FALSE(fake.connection->view().audioInput());
}

TEST_CASE("The state follows the key (M8)") {
    FakeConnection fake(false);
    const ModelConnection::Watcher watcher(*fake.connection);
    auto& connection = *fake.connection;
    const auto api = pickApi(fake);
    connection.chooseRoute(api.route);
    CHECK(waitFor(connection, [&](const auto& v) { return keyOf(v, api.route).isStored == false; }));
    CHECK(stateOf(connection.view()) == ConnectionState::notConnected);
    connection.saveKey(api.route, "wrong-key");
    CHECK(waitFor(connection, [](const auto& v) { return stateOf(v) == ConnectionState::notSignedIn; }));
    connection.saveKey(api.route, api.goodKey);
    CHECK(waitFor(connection, [](const auto& v) { return stateOf(v) == ConnectionState::connected; }));
    CHECK(waitFor(connection, [&](const auto& v) { return keyOf(v, api.route).isStored == true; }));
    connection.removeKey(api.route);
    CHECK(waitFor(connection, [](const auto& v) { return stateOf(v) == ConnectionState::notConnected; }));
    CHECK(waitFor(connection, [&](const auto& v) { return keyOf(v, api.route).isStored == false; }));
    CHECK(api.keys.key().empty());
    CHECK(api.otherKeys.reads() == 0);
}

TEST_CASE("A key that is already in the keychain becomes known with the first check") { // M5
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    api.keys.write(api.goodKey);
    CHECK_FALSE(keyOf(fake.connection->view(), api.route).isStored);
    fake.connection->chooseRoute(api.route);
    CHECK_FALSE(keyOf(fake.connection->view(), api.route).isStored);
    const ModelConnection::Watcher watcher(*fake.connection);
    CHECK(waitFor(*fake.connection, [&](const auto& v) { return keyOf(v, api.route).isStored == true; }));
}

TEST_CASE("A problem of the keychain arrives as a message for its route") { // M5
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    const auto other = api.route == Route::claudeApi ? Route::openRouter : Route::claudeApi;
    auto& connection = *fake.connection;
    api.keys.setProblem("No permission.");
    connection.saveKey(api.route, "key"); // no route is active
    CHECK(
        waitFor(connection, [&](const auto& v) { return keyOf(v, api.route).problem == "No permission."; }));
    CHECK_FALSE(keyOf(connection.view(), api.route).isStored);
    CHECK(keyOf(connection.view(), other) == ModelConnection::KeyView{});

    api.keys.setProblem("");
    connection.saveKey(api.route, "  ");
    CHECK(waitFor(connection,
                  [&](const auto& v) { return keyOf(v, api.route).problem == "The key is empty."; }));
    connection.saveKey(api.route, "key");
    connection.saveKey(api.route, "key"); // the same result, and the interface must know it
    CHECK(waitForKey(connection, api.route, 4));
    CHECK(keyOf(connection.view(), api.route).problem.isEmpty());
    CHECK_FALSE(keyOf(connection.view(), api.route).isBusy);
}

TEST_CASE("Without a watcher the connection sends nothing") {
    FakeConnection fake;
    const auto api = pickApi(fake);
    fake.connection->chooseRoute(api.route);
    fake.connection->saveKey(api.route, api.goodKey);
    REQUIRE(waitForKey(*fake.connection, api.route));
    CHECK_FALSE(fake.connection->view().isChecking);
    CHECK(fake.api->requests() == 0);
    CHECK(fake.router->looks() == 0);
    CHECK(api.keys.reads() == 0);
}

TEST_CASE("The view tells while a check runs (M8)") {
    FakeConnection fake;
    auto& connection = *fake.connection;
    const ModelConnection::Watcher watcher(connection);
    fake.routerKeys->write(FakeRouter::kGoodKey);
    fake.router->holdLooks(true);
    connection.chooseRoute(Route::openRouter);
    CHECK(connection.view().isChecking); // from the first moment
    REQUIRE(runUntil([&] { return fake.router->looks() == 1; }));
    CHECK(connection.view().isChecking);
    fake.router->holdLooks(false);
    CHECK(waitFor(connection, [](const auto& v) { return !v.isChecking; }));
    CHECK(stateOf(connection.view()) == ConnectionState::connected);

    connection.checkNow();
    CHECK(waitFor(connection, [&](const auto& v) { return !v.isChecking && fake.router->looks() == 2; }));
    connection.chooseModel("a-model"); // the connection is the same
    CHECK_FALSE(connection.view().isChecking);
    connection.chooseRoute(Route::none);
    CHECK_FALSE(connection.view().isChecking);
}

TEST_CASE("The regular looks at the agent tool do not count as a check") { // the screen would flicker
    FakeConnection fake;
    const ModelConnection::Watcher watcher(*fake.connection);
    REQUIRE(waitFor(*fake.connection, [](const auto& v) { return !v.isChecking; }));
    const double end = CFAbsoluteTimeGetCurrent() + 1.5;
    bool wasChecking = false;
    while (CFAbsoluteTimeGetCurrent() < end) {
        wasChecking |= fake.connection->view().isChecking;
        runMessages(0.005);
    }
    CHECK_FALSE(wasChecking);
}

TEST_CASE("A choice in a different program arrives here also") {
    FakeConnection fake;
    ModelConnection other(fake.parts);
    CHECK(fake.connection->view().route == Route::agent);
    other.chooseRoute(Route::none);
    CHECK(waitFor(*fake.connection, [](const auto& v) { return v.route == Route::none; }));
}

TEST_CASE(
    "A new or removed key in a different program arrives here also, without the key in the file") { // M5
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    auto& here = *fake.connection;
    ModelConnection other(fake.partsOfOtherProgram());
    here.chooseRoute(api.route);
    const ModelConnection::Watcher watcher(here);
    REQUIRE(waitFor(here, [&](const auto& v) { return keyOf(v, api.route).isStored == false; }));

    other.saveKey(api.route, api.goodKey);
    CHECK(waitFor(here, [](const auto& v) { return stateOf(v) == ConnectionState::connected; }));
    CHECK(waitFor(here, [&](const auto& v) { return keyOf(v, api.route).isStored == true; }));
    CHECK_FALSE(fake.parts.settingsFile.loadFileAsString().contains(juce::String(api.goodKey)));
    other.saveKey(api.route, "wrong-key"); // each new key counts
    CHECK(waitFor(here, [](const auto& v) { return stateOf(v) == ConnectionState::notSignedIn; }));
    other.removeKey(api.route);
    CHECK(waitFor(here, [](const auto& v) { return stateOf(v) == ConnectionState::notConnected; }));
    CHECK(waitFor(here, [&](const auto& v) { return keyOf(v, api.route).isStored == false; }));
    CHECK(api.otherKeys.reads() == 0);
}

TEST_CASE("A key that a different program removed is not used, also without an editor") { // M5
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    auto& here = *fake.connection;
    ModelConnection other(fake.partsOfOtherProgram());
    api.keys.write(api.goodKey);
    here.chooseRoute(api.route);
    CancelToken token;
    here.provider()->refresh(token); // a generation reads the key in the same way
    REQUIRE(stateOf(here.view()) == ConnectionState::connected);
    const auto revision = here.choiceRevision();
    other.removeKey(api.route);
    CHECK(runUntil([&] {
        here.provider()->refresh(token);
        return stateOf(here.view()) == ConnectionState::notConnected;
    }));
    CHECK(here.choiceRevision() == revision); // the provider and the model are the same
}

TEST_CASE("A key that did not change is not read again") { // macOS could ask the user again
    FakeConnection fake(false);
    const auto api = pickApi(fake);
    api.keys.write(api.goodKey);
    fake.connection->chooseRoute(api.route);
    const ModelConnection::Watcher watcher(*fake.connection);
    REQUIRE(
        waitFor(*fake.connection, [](const auto& v) { return stateOf(v) == ConnectionState::connected; }));
    ModelConnection other(fake.partsOfOtherProgram());
    api.keys.setProblem("No permission.");
    other.saveKey(api.route, "a-key");
    REQUIRE(waitForKey(other, api.route)); // it failed, so the key before is still there
    other.chooseModel("a-model");
    REQUIRE(waitFor(*fake.connection, [](const auto& v) { return v.model == "a-model"; }));
    runMessages(0.1);
    CHECK(api.keys.reads() == 1);
}

TEST_CASE("A look at a slow server does not stop other work") {
    FakeConnection fake;
    auto& connection = *fake.connection;
    fake.routerKeys->write(FakeRouter::kGoodKey);
    fake.router->holdLooks(true);
    connection.chooseRoute(Route::openRouter);
    std::optional<ModelConnection::Watcher> watcher(std::in_place, connection);
    REQUIRE(runUntil([&] { return fake.router->looks() == 1; }));

    SECTION("A key goes to the keychain, and then a new look starts") {
        connection.saveKey(Route::claudeApi, FakeApi::kGoodKey);
        CHECK(waitForKey(connection, Route::claudeApi));
        CHECK(fake.keys->key() == FakeApi::kGoodKey);
        CHECK(runUntil([&] { return fake.router->looks() == 2; }));
        CHECK(connection.view().isChecking);
    }
    SECTION("A new route gets its state") {
        fake.keys->write(FakeApi::kGoodKey);
        connection.chooseRoute(Route::claudeApi);
        CHECK(waitFor(connection, [](const auto& v) { return stateOf(v) == ConnectionState::connected; }));
        CHECK(fake.router->status().state ==
              ConnectionState::notConnected); // the cancelled look does not count
    }
    SECTION("The user can check again") {
        connection.checkNow();
        CHECK(runUntil([&] { return fake.router->looks() == 2; }));
        CHECK(connection.view().isChecking);
    }
    SECTION("The end does not wait for the server") {
        watcher.reset();
        fake.connection.reset();
    }
    fake.router->holdLooks(false);
}

TEST_CASE("A choice changes only its own part of the settings file") { // M6
    FakeConnection fake(false);
    fake.routerKeys->write(FakeRouter::kGoodKey);
    auto& here = *fake.connection;
    ModelConnection other(fake.partsOfOtherProgram());
    here.chooseRoute(Route::openRouter);
    fake.router->holdLooks(true); // so the thread of `here` does not read the file
    const ModelConnection::Watcher watcher(here);
    REQUIRE(runUntil([&] { return fake.router->looks() == 1; }));
    REQUIRE(waitFor(other, [](const auto& v) { return v.route == Route::openRouter; }));

    SECTION("A new model does not bring back the old route") {
        other.chooseRoute(Route::none);
        here.chooseModel("company/model-b");
        CHECK(here.view().route == Route::none);
    }
    SECTION("A new model stays with the provider that the user saw") {
        other.chooseRoute(Route::claudeApi);
        here.chooseModel("company/model-b");
        CHECK(here.view().model != "company/model-b");
        CHECK(here.view().route == Route::claudeApi);
    }
    SECTION("A new route does not bring back an old model or an old key") {
        other.chooseModel("company/model-b");
        other.saveKey(Route::claudeApi, FakeApi::kGoodKey);
        REQUIRE(waitForKey(other, Route::claudeApi));
        here.chooseRoute(Route::claudeApi);
        CHECK(waitFor(here, [](const auto& v) { return stateOf(v) == ConnectionState::connected; }));
        here.chooseRoute(Route::none);
    }
    const ModelConnection next(fake.parts);
    CHECK(next.view().route == here.view().route);
    here.chooseRoute(Route::openRouter);
    CHECK(here.view().model == "company/model-b");
    fake.router->holdLooks(false);
}

TEST_CASE("Only the user makes GrooveLM forget a limit of the agent tool (M8)") {
    FakeConnection fake(false);
    auto& connection = *fake.connection;
    const auto looksAfter = [&](const auto& action) {
        const int before = *fake.newAgentLooks;
        action();
        return *fake.newAgentLooks - before;
    };
    CHECK(looksAfter([&] { connection.chooseRoute(Route::claudeApi); }) == 0);
    CHECK(looksAfter([&] { connection.chooseRoute(Route::agent); }) == 0);
    CHECK(looksAfter([&] { connection.checkNow(); }) == 1);
    std::optional<ModelConnection::Watcher> first, second;
    CHECK(looksAfter([&] { first.emplace(connection); }) == 0);
    CHECK(looksAfter([&] { second.emplace(connection); }) == 0);
    CHECK(looksAfter([&] { runMessages(1.5); }) == 0); // the regular looks ask only for the last result
    second.reset();
    first.reset();
    CHECK(looksAfter([&] { first.emplace(connection); }) == 0);
}

TEST_CASE("The processor generates with the provider of the connection (G1)") {
    FakeConnection fake;
    Host host(juce::AudioProcessor::wrapperType_VST3, fake.connection);
    const auto id = host.session().tracks[0].id;
    fake.agent->answer(R"({"prompt":"x","replaced":false})");
    fake.agent->answer("not usable");
    fake.agent->answer("not usable");
    host.processor->editSession([&](SessionController& c) { c.setPrompt(id, "new text"); });
    host.processor->generate(id);
    REQUIRE(runUntil([&] {
        bool pending = true;
        host.processor->gate().tryRead([&](const SessionController& c) { pending = c.hasPendingChange(); });
        return !pending;
    }));
    CHECK(fake.agent->requests().size() == 3); // the names, the part and its repair
    CHECK(fake.agent->lastRequest().model == "fake-model");

    fake.connection->chooseRoute(Route::none);
    host.processor->generate(id);
    host.processor->gate().tryRead([&](const SessionController& c) {
        CHECK(c.status(id).failed);
        CHECK(c.status(id).message.find("not connected to a model") != std::string::npos);
    });
}

TEST_CASE("Work without a model stops the generation that runs, without an action in the editor") { // Q8
    FakeConnection fake;
    Host host(juce::AudioProcessor::wrapperType_VST3, fake.connection);
    const auto id = host.session().tracks[0].id;
    host.processor->generate(id);
    REQUIRE(fake.agent->waitForRequests(1));
    fake.connection->chooseRoute(Route::none);
    CHECK(runUntil([&] { return fake.agent->cancelledRequests() == 1; }));
    fake.agent->answer("too late");
    host.waitUntilIdle();
    CHECK(fake.agent->requests().size() == 1);
}
