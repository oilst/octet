// The key, refresh() and the cancellation of a request. tests/claude has the tests of the common part.
#include "OpenRouterTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <thread>

using namespace octet;
using namespace octet::test;

namespace {

const ConnectionStatus kConnected{ConnectionState::connected, {}};

} // namespace

TEST_CASE("refresh() asks for the data of the key, then for the list of the models") {
    OpenRouterRig rig;
    CHECK(rig.provider.status().state == ConnectionState::notConnected);
    CHECK(rig.refreshWithList({listedModel("a/b", "B")}) == kConnected);
    const auto requests = rig.transport->requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[0].url == "https://openrouter.ai/api/v1/key");
    CHECK(requests[1].url == "https://openrouter.ai/api/v1/models");
    const std::vector<std::pair<std::string, std::string>> headers = {
        {"Authorization", "Bearer " + kTestKey}};
    for (const HttpRequest& http : requests) {
        CHECK(http.method == "GET");
        CHECK(http.body.empty());
        CHECK(http.headers == headers);
    }
}

TEST_CASE("refresh() shows an error and ends it, and asks for no list after an error") {
    OpenRouterRig rig;
    CHECK(rig.refresh(errorReply(401)).state == ConnectionState::notSignedIn);
    CHECK(rig.refresh(errorReply(429)).state == ConnectionState::rateLimited);
    CHECK(rig.refresh(errorReply(500)).state == ConnectionState::error);
    CHECK(contains(rig.refresh(errorReply(404)).message, "status 404"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.refresh({0, {}, {}, "There is no network.", false}) ==
          ConnectionStatus{ConnectionState::error, "There is no network."});
    CHECK(rig.requestCount() == 5);
    CHECK(rig.refresh() == kConnected);
}

TEST_CASE("A good look does not end a problem that only a request can see (M8)") {
    const auto [status, type, time, seconds] = GENERATE(table<int, std::string, std::string, int>({
        {429, "rate_limit_exceeded", "20", 20},
        {429, "rate_limit_exceeded", "", 60},
        {402, "payment_required", "", 600},
        {403, "permission_denied", "", 60},
    }));
    CAPTURE(status, time);
    OpenRouterRig rig;
    FakeReply reply = errorReply(status, type);
    reply.headers = {{"retry-after", time}};
    rig.send(reply);
    const ConnectionStatus problem = rig.provider.status();
    CHECK(problem.state != ConnectionState::connected);
    CHECK(rig.refreshWithList({listedModel("a/b", "B")}) == problem);
    CHECK(rig.otherModels().size() == 1); // the key is good, so the list loads
    SECTION("it ends after its time") {
        rig.time = std::chrono::milliseconds(seconds * 1000 - 1);
        CHECK(rig.refresh() == problem);
        rig.time = std::chrono::seconds(seconds);
        CHECK(rig.refresh() == kConnected);
    }
    SECTION("forgetKey() ends it") {
        rig.provider.forgetKey();
        CHECK(rig.refresh() == kConnected);
    }
}

TEST_CASE("The status 200 without the data of a key does not prove the key") {
    OpenRouterRig rig;
    const std::string body = GENERATE("", "{}", "<html>Sign in</html>", R"({"data":[]})", R"({"data":null})");
    CHECK(rig.refresh(answerReply(body)).state == ConnectionState::error);
    CHECK(contains(rig.provider.status().message, "cannot read"));
}

TEST_CASE("A management key cannot send requests to a model") {
    OpenRouterRig rig;
    Json data = keyData();
    data["is_management_key"] = true;
    CHECK(rig.refresh(keyReply(data)).state == ConnectionState::notSignedIn);
    CHECK(contains(rig.provider.status().message, "management key"));
}

TEST_CASE("A spent budget is an error before the next request") {
    OpenRouterRig rig;
    const auto [remaining, isSpent] =
        GENERATE(table<double, bool>({{0.01, false}, {0.0, true}, {-2.0, true}}));
    Json data = keyData();
    data["effective_budget"] = {{"scope", "key_limit"}, {"limit_usd", 50}, {"remaining_usd", remaining}};
    CHECK((rig.refresh(keyReply(data)).state == ConnectionState::error) == isSpent);
    CHECK(contains(rig.provider.status().message, "spending limit") == isSpent);
}

TEST_CASE("Without a key the provider sends nothing") {
    OpenRouterRig rig;
    rig.key.text = "";
    rig.provider.refresh(rig.token);
    CHECK(rig.state() == ConnectionState::notConnected);
    CHECK(contains(rig.provider.status().message, "There is no key for OpenRouter."));
    CHECK(rig.send().model == kOpus);
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("cancel() stops a request that waits for the transport, and the status does not change") {
    OpenRouterRig rig;
    const bool isRefresh = GENERATE(true, false);
    const ConnectionStatus before = rig.refresh(errorReply(429));
    const std::string body = GENERATE(std::string(), kProcessing, message("{}"));
    rig.transport->add({200, body, {}, {}, true});
    ModelAnswer answer;
    std::thread thread([&] {
        if (isRefresh)
            rig.provider.refresh(rig.token);
        else
            answer = rig.send();
    });
    const bool isWaiting = rig.transport->waitForWaiting(1);
    CHECK(rig.provider.status() == before);
    rig.token.cancel();
    thread.join();
    REQUIRE(isWaiting);
    CHECK(answer.text.empty());
    CHECK(answer.error.empty() == isRefresh);
    CHECK(rig.provider.status() == before);
    CHECK(rig.requestCount() == 2);
}

TEST_CASE("The connection is good while the list of the models loads, and cancel() stops the list") {
    OpenRouterRig rig;
    rig.transport->add(keyReply());
    rig.transport->add({200, "{\"data\":[", {}, {}, true});
    std::thread thread([&] { rig.provider.refresh(rig.token); });
    const bool isWaiting = rig.transport->waitForWaiting(1);
    CHECK(rig.provider.status() == kConnected);
    CHECK(rig.provider.models().size() == 4); // returns while the list loads

    // A second refresh at the same time does not load a second list and does not wait for the first one.
    CancelToken other;
    rig.transport->add(keyReply());
    rig.provider.refresh(other);
    CHECK(rig.requestCount() == 3);

    rig.token.cancel();
    thread.join();
    REQUIRE(isWaiting);
    CHECK(rig.provider.status() == kConnected);
    CHECK(rig.provider.models().size() == 4);

    // The list that did not arrive does not block the next one.
    rig.transport->add(keyReply());
    rig.transport->add(listReply({listedModel("a/b", "B")}));
    rig.provider.refresh(other);
    CHECK(rig.provider.models().size() == 5);
}

TEST_CASE("Different threads can use the provider at the same time") {
    // Each request gets the reply for its address, in each order of the threads.
    class AddressTransport : public HttpTransport {
        HttpResponse send(const HttpRequest& request, const std::function<void(std::string_view)>& onData,
                          CancelToken&) override {
            onData(request.url.ends_with("/key")      ? keyReply().body
                   : request.url.ends_with("/models") ? listReply({listedModel("a/b", "B")}).body
                                                      : message("{}"));
            return {200, {}, {}};
        }
    };
    constexpr int count = 8;
    std::atomic<int> hours{0}; // each refresh loads the list again
    OpenRouterProvider provider(
        std::make_shared<AddressTransport>(), [] { return ApiKey{kTestKey, {}}; },
        [&] { return OpenRouterProvider::Clock::time_point(std::chrono::hours(++hours)); });
    std::atomic<int> answers{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i)
        threads.emplace_back([&] {
            CancelToken token;
            for (int turn = 0; turn < 20; ++turn) {
                provider.refresh(token);
                const bool hasAnswer = provider.send(OpenRouterRig::request("a/b"), token).text == "{}";
                const std::size_t models = provider.models().size();
                answers += hasAnswer && (models == 4 || models == 5) ? 1 : 0;
            }
        });
    for (std::thread& thread : threads)
        thread.join();
    CHECK(answers == count * 20);
    CHECK(provider.models().size() == 5);
    CHECK(provider.status() == kConnected);
}
