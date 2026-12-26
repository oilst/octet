// The key, refresh() and the cancellation of a request.
#include "ClaudeTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <mutex>
#include <stdexcept>
#include <thread>

using namespace octet;
using namespace octet::test;

namespace {

const ConnectionStatus kConnected{ConnectionState::connected, {}};

/// A provider whose readKey waits at a barrier of the test in each call.
struct SlowKeyRig {
    std::shared_ptr<FakeTransport> transport = std::make_shared<FakeTransport>();
    std::vector<Barrier> barriers{8}; // one for each call
    std::atomic<int> calls{0};
    std::atomic<int> running{0};
    std::atomic<bool> hasOverlap{false};
    ClaudeProvider provider{transport, [this] { return readKey(); }};

    ApiKey readKey() {
        if (++running > 1)
            hasOverlap = true;
        const int call = calls++;
        barriers.at(static_cast<std::size_t>(call)).pass();
        --running;
        return {"key-" + std::to_string(call), {}};
    }
    std::string sentKey(std::size_t request) const {
        const HttpRequest sent = transport->requests().at(request);
        for (const auto& [name, value] : sent.headers)
            if (name == "x-api-key")
                return value;
        return {};
    }
};

} // namespace

TEST_CASE("A new provider is not connected and says why") {
    ClaudeRig rig;
    CHECK(rig.state() == ConnectionState::notConnected);
    CHECK_FALSE(rig.provider.status().message.empty());
}

TEST_CASE("refresh() asks for the list of the models") {
    ClaudeRig rig;
    CHECK(rig.refresh() == kConnected);
    REQUIRE(rig.requestCount() == 1);
    const HttpRequest http = rig.transport->requests().front();
    CHECK(http.method == "GET");
    CHECK(http.url == "https://api.anthropic.com/v1/models?limit=1");
    CHECK(http.body.empty());
    const std::vector<std::pair<std::string, std::string>> headers = {{"x-api-key", kTestKey},
                                                                      {"anthropic-version", "2026-10-21"}};
    CHECK(http.headers == headers);
}

TEST_CASE("refresh() shows an error and ends it") {
    ClaudeRig rig;
    CHECK(rig.refresh(errorReply(401, "authentication_error")).state == ConnectionState::notSignedIn);
    CHECK(rig.refresh(errorReply(429, "rate_limit_error")).state == ConnectionState::rateLimited);
    CHECK(rig.refresh() == kConnected);
    CHECK(rig.refresh(errorReply(529, "overloaded_error")).state == ConnectionState::error);
    CHECK(rig.refresh() == kConnected);
    CHECK(rig.refresh(errorReply(404, "not_found_error")).state == ConnectionState::error);
    CHECK(rig.refresh({0, {}, {}, "There is no network.", false}) ==
          ConnectionStatus{ConnectionState::error, "There is no network."});
    CHECK(rig.refresh() == kConnected);
}

TEST_CASE("Without a key the provider sends nothing") {
    ClaudeRig rig;
    rig.key.text = GENERATE("", " \r\n");
    rig.provider.refresh(rig.token);
    const ConnectionStatus status = rig.provider.status();
    CHECK(status.state == ConnectionState::notConnected);
    CHECK(contains(status.message, "Enter a key in the model settings."));
    const ModelAnswer answer = rig.send();
    CHECK(answer.error == status.message);
    CHECK(answer.model == "claude-opus-5-6");
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("A problem with the store of the key is the status") {
    ClaudeRig rig;
    rig.key = {"", "The keychain is locked."};
    CHECK(rig.send().error == "The keychain is locked.");
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::error, "The keychain is locked."});
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("An exception of readKey is a problem, and the next read can work") {
    auto transport = std::make_shared<FakeTransport>();
    bool throws = true;
    ClaudeProvider provider(transport, [&]() -> ApiKey {
        if (throws)
            throw std::runtime_error("secret");
        return {kTestKey, {}};
    });
    CancelToken token;
    provider.refresh(token);
    CHECK(provider.status().state == ConnectionState::error);
    CHECK_FALSE(contains(provider.status().message, "secret"));
    throws = false;
    provider.forgetKey();
    transport->add(answerReply("{}"));
    provider.refresh(token);
    CHECK(provider.status() == kConnected);
}

TEST_CASE("A key with incorrect characters does not go into a header") {
    ClaudeRig rig;
    rig.key.text = GENERATE("abc\r\nx-other: 1", "abc def", "abc\xC3\xA4");
    CHECK(contains(rig.send().error, "characters"));
    CHECK(rig.state() == ConnectionState::notSignedIn);
    CHECK(rig.requestCount() == 0);
}

TEST_CASE("The provider removes the space around a key") {
    ClaudeRig rig;
    rig.key.text = " " + kTestKey + "\n";
    CHECK(rig.refresh() == kConnected);
    CHECK(rig.transport->requests().front().headers.front().second == kTestKey);
}

TEST_CASE("The provider reads the key one time until forgetKey()") {
    ClaudeRig rig;
    CHECK(rig.keyReads == 0);
    rig.refresh();
    rig.send();
    rig.refresh();
    CHECK(rig.keyReads == 1);
    rig.key.text = "new-key";
    rig.provider.forgetKey();
    CHECK(rig.keyReads == 1);
    CHECK(rig.refresh() == kConnected);
    CHECK(rig.keyReads == 2);
    CHECK(rig.transport->requests().back().headers.front().second == "new-key");
}

TEST_CASE("The provider reads a problem of the key store one time until forgetKey()") {
    ClaudeRig rig;
    rig.key = {"", "The user refused the access."};
    rig.refresh();
    rig.refresh();
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.keyReads == 1); // a second read could ask the user again
}

TEST_CASE("The provider finds a key that a different program changed") {
    ClaudeRig rig;
    const bool isRefresh = GENERATE(true, false);
    rig.key.text = GENERATE(as<std::string>(), "", "a b", "old-key");
    if (rig.key.text == "old-key")
        rig.transport->add(errorReply(401, "authentication_error"));
    if (isRefresh)
        rig.provider.refresh(rig.token);
    else
        rig.send();
    CHECK(rig.state() ==
          (rig.key.text.empty() ? ConnectionState::notConnected : ConnectionState::notSignedIn));
    rig.key.text = "new-key";
    if (isRefresh)
        rig.refresh();
    else
        rig.send(answerReply(message("{}")));
    CHECK(rig.provider.status() == kConnected);
    CHECK(rig.transport->requests().back().headers.front().second == "new-key");
    CHECK(rig.keyReads == 2);
}

TEST_CASE("A good look does not end a problem that only a request can see (M8)") {
    const auto [status, type, time, seconds] = GENERATE(table<int, std::string, std::string, int>({
        {429, "rate_limit_error", "20", 20},
        {429, "rate_limit_error", "", 60},
        {402, "billing_error", "", 600},
        {403, "permission_error", "", 60},
    }));
    CAPTURE(status, time);
    ClaudeRig rig;
    FakeReply reply = errorReply(status, type);
    reply.headers = {{"retry-after", time}};
    rig.send(reply);
    const ConnectionStatus problem = rig.provider.status();
    CHECK(problem.state != ConnectionState::connected);
    CHECK(rig.refresh() == problem);

    SECTION("it ends after its time") {
        rig.time = std::chrono::milliseconds(seconds * 1000 - 1);
        CHECK(rig.refresh() == problem);
        rig.time = std::chrono::seconds(seconds);
        CHECK(rig.refresh() == kConnected);
    }
    SECTION("a good request ends it") {
        rig.send(answerReply(message("{}")));
        CHECK(rig.provider.status() == kConnected);
        CHECK(rig.refresh() == kConnected);
    }
    SECTION("a request with a different problem replaces it") {
        rig.send(FakeReply{0, {}, {}, "There is no network.", false});
        CHECK(rig.provider.status().message == "There is no network.");
        CHECK(rig.refresh() == kConnected);
    }
    SECTION("forgetKey() ends it") {
        rig.provider.forgetKey();
        CHECK(rig.provider.status() == problem);
        CHECK(rig.refresh() == kConnected);
    }
    SECTION("a look that finds a problem shows it, and then the old problem comes back") {
        CHECK(rig.refresh({0, {}, {}, "There is no network.", false}).message == "There is no network.");
        CHECK(rig.refresh() == problem);
    }
    SECTION("a request that GrooveLM cannot send does not end it") {
        ModelRequest request = ClaudeRig::request();
        request.schema = "no JSON";
        CHECK_FALSE(rig.provider.send(request, rig.token).error.empty());
        CHECK(rig.provider.status() == problem);
        CHECK(rig.refresh() == problem);
    }
}

TEST_CASE("A good look ends a problem of the network or of the service at once") {
    ClaudeRig rig;
    rig.send(GENERATE(FakeReply{0, {}, {}, "There is no network.", false}, errorReply(504, "timeout_error")));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.refresh() == kConnected);
}

TEST_CASE("Requests at the same time share one read of the key, and status() does not wait for it") {
    constexpr int count = 8;
    SlowKeyRig rig;
    for (std::size_t call = 1; call < rig.barriers.size(); ++call)
        rig.barriers[call].open(); // an incorrect second read must fail the test and not stop it
    std::atomic<int> started{0};
    std::atomic<int> answers{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i) {
        rig.transport->add(answerReply(message("{}")));
        threads.emplace_back([&] {
            CancelToken token;
            ++started;
            if (rig.provider.send(ClaudeRig::request(), token).text == "{}")
                ++answers;
        });
    }
    const bool isReading = rig.barriers[0].waitForArrivals(1);
    CHECK(rig.provider.status().state == ConnectionState::notConnected); // returns while readKey waits
    // The test passes at each speed. The turns only give an incorrect provider the time for a second read.
    while (started < count)
        std::this_thread::yield();
    for (int turn = 0; turn < 1000; ++turn)
        std::this_thread::yield();
    rig.barriers[0].open();
    for (std::thread& thread : threads)
        thread.join();
    CHECK(isReading);
    CHECK(rig.calls == 1);
    CHECK_FALSE(rig.hasOverlap);
    CHECK(answers == count);
}

TEST_CASE("forgetKey() does not wait for a read, and the provider does not use the old key") {
    SlowKeyRig rig;
    rig.transport->add(answerReply(message("{}")));
    rig.transport->add(answerReply(message("{}")));
    CancelToken tokens[2];
    std::thread first([&] { rig.provider.send(ClaudeRig::request(), tokens[0]); });
    REQUIRE(rig.barriers[0].waitForArrivals(1));
    rig.provider.forgetKey(); // returns while readKey waits
    std::thread second([&] { rig.provider.send(ClaudeRig::request(), tokens[1]); });
    rig.barriers[1].open();
    rig.barriers[0].open();
    first.join();
    second.join();
    CHECK(rig.calls == 2);
    CHECK_FALSE(rig.hasOverlap);
    CHECK(rig.sentKey(0) == "key-1");
    CHECK(rig.sentKey(1) == "key-1");
}

TEST_CASE("A request that waits for the read of a different request stops after cancel()") {
    SlowKeyRig rig;
    rig.transport->add(answerReply("{}"));
    CancelToken tokens[2];
    std::thread first([&] { rig.provider.refresh(tokens[0]); });
    REQUIRE(rig.barriers[0].waitForArrivals(1));
    ModelAnswer answer;
    std::thread second([&] { answer = rig.provider.send(ClaudeRig::request(), tokens[1]); });
    tokens[1].cancel();
    second.join(); // while the first request still waits
    CHECK(contains(answer.error, "cancelled"));
    CHECK(rig.transport->requests().empty());
    rig.barriers[0].open();
    first.join();
    CHECK(rig.provider.status() == kConnected);
}

TEST_CASE("After cancel() during the read, the provider keeps the key and sends nothing") {
    SlowKeyRig rig;
    CancelToken token;
    ModelAnswer answer;
    std::thread thread([&] { answer = rig.provider.send(ClaudeRig::request(), token); });
    REQUIRE(rig.barriers[0].waitForArrivals(1));
    token.cancel();
    rig.barriers[0].open();
    thread.join();
    CHECK(contains(answer.error, "cancelled"));
    CHECK(rig.transport->requests().empty());
    CHECK(rig.provider.status().state == ConnectionState::notConnected);

    CancelToken next;
    rig.transport->add(answerReply("{}"));
    rig.provider.refresh(next);
    CHECK(rig.provider.status() == kConnected);
    CHECK(rig.calls == 1);
}

TEST_CASE("cancel() stops a request that waits for the transport, and the status does not change") {
    ClaudeRig rig;
    const bool isConnected = GENERATE(true, false);
    const ConnectionStatus before =
        isConnected ? rig.refresh() : rig.refresh(errorReply(429, "rate_limit_error"));
    const bool isRefresh = GENERATE(true, false);
    // The body can also be complete already. The user does not want it.
    const std::string body = GENERATE(std::string(), messageStart("m"), message("{}"));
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

TEST_CASE("A cancelled request does nothing") {
    ClaudeRig rig;
    rig.token.cancel();
    CHECK(contains(rig.send().error, "cancelled"));
    rig.provider.refresh(rig.token);
    CHECK(rig.keyReads == 0);
    CHECK(rig.requestCount() == 0);
    CHECK(rig.state() == ConnectionState::notConnected);
}

TEST_CASE("cancel() stops only its own request") {
    ClaudeRig rig;
    rig.transport->add({200, {}, {}, {}, true});
    std::thread thread([&] { rig.send(); });
    const bool isWaiting = rig.transport->waitForWaiting(1);
    CancelToken other;
    rig.transport->add(answerReply(message("{}")));
    const ModelAnswer answer = rig.provider.send(ClaudeRig::request(), other);
    rig.token.cancel();
    thread.join();
    REQUIRE(isWaiting);
    CHECK(answer.text == "{}");
    CHECK(rig.provider.status() == kConnected);
}

TEST_CASE("The end of a request with an old key does not change the status") {
    // The transport changes the key in the middle of the request.
    class ChangingTransport : public HttpTransport {
    public:
        std::function<void()> onSend;
        HttpResponse send(const HttpRequest&, const std::function<void(std::string_view)>&,
                          CancelToken&) override {
            onSend();
            return {401, {}, {}};
        }
    };
    auto transport = std::make_shared<ChangingTransport>();
    ClaudeProvider provider(transport, [] { return ApiKey{kTestKey, {}}; });
    transport->onSend = [&] { provider.forgetKey(); };
    CancelToken token;
    const ModelAnswer answer = provider.send(ClaudeRig::request(), token);
    CHECK(contains(answer.error, "not correct"));
    CHECK(provider.status().state == ConnectionState::notConnected);
}

TEST_CASE("A limit of a request that runs during a check of the user is not lost (M8)") {
    class CheckingTransport : public HttpTransport {
    public:
        std::function<void()> onMessage;
        HttpResponse send(const HttpRequest& request, const std::function<void(std::string_view)>&,
                          CancelToken&) override {
            if (request.method == "GET")
                return {200, {}, {}};
            onMessage();
            return {429, {}, {}};
        }
    };
    auto transport = std::make_shared<CheckingTransport>();
    std::string key = kTestKey;
    ClaudeProvider provider(transport, [&] { return ApiKey{key, {}}; });
    CancelToken token;
    const bool isNewKey = GENERATE(false, true);
    transport->onMessage = [&] { // the user clicks "Check again", or saves a different key
        if (isNewKey)
            key = "different-key";
        provider.forgetKey();
        provider.refresh(token);
        CHECK(provider.status() == kConnected);
    };
    provider.send(ClaudeRig::request(), token);
    CHECK(provider.status().state == (isNewKey ? ConnectionState::connected : ConnectionState::rateLimited));
}
