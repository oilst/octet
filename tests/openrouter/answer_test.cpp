#include "OpenRouterTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

using namespace octet;
using namespace octet::test;

namespace {

const std::string kAnswer = "{\"title\":\"P\xC3\xA4"
                            "d\\n\",\"code\":\"a \\\"b\\\"\"}";

std::string withLineEnd(const std::string& text, const std::string& lineEnd) {
    std::string result;
    for (const char c : text)
        result += c == '\n' ? lineEnd : std::string(1, c);
    return result;
}

} // namespace

TEST_CASE("An answer has the text and the model, and the provider is connected") {
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send(answerReply(message(kAnswer)));
    CHECK(answer.text == kAnswer);
    CHECK(answer.error.empty());
    CHECK(answer.model == kOpus);
    CHECK_FALSE(answer.isRepeated);
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
}

TEST_CASE("A stream can be cut at any byte") {
    const std::string lineEnd = GENERATE("\n", "\r\n");
    const std::string thought =
        event(chunk({{"role", "assistant"}, {"content", ""}, {"reasoning", "hidden"}})) +
        event(chunk({{"role", "assistant"}, {"content", nullptr}, {"reasoning", "hidden"}}));
    const std::string body = withLineEnd(kProcessing + thought + kProcessing + message(kAnswer), lineEnd);
    OpenRouterRig rig;
    SECTION("in pieces of the same size") {
        rig.transport->setPieceSize(GENERATE(1u, 2u, 3u, 7u, 64u));
        CHECK(rig.send(answerReply(body)).text == kAnswer);
    }
    SECTION("in two pieces, at each byte") {
        // The second piece can be longer than the first one, so the start of the body gets a comment that
        // moves the cut.
        const std::size_t size = body.size();
        int wrong = 0;
        for (std::size_t cut = 1; cut < size; ++cut) {
            const std::string filler = ":" + std::string(size, 'x') + lineEnd;
            rig.transport->setPieceSize(filler.size() + cut);
            wrong += rig.send(answerReply(filler + body)).text == kAnswer ? 0 : 1;
        }
        CHECK(wrong == 0);
    }
}

TEST_CASE("Unknown and damaged chunks do not change the answer") {
    const std::string noise =
        event({{"type", "chunk_of_the_future"}}) + "data: this is not JSON\n\n" + "data: [1,2]\n\n" +
        "data: null\n\n" + "data:\n\n" + "id: 7\nretry: 10\n\n" + "event: other\n\n" +
        event({{"choices", nullptr}}) + event({{"choices", Json::array()}, {"usage", {{"cost", 1}}}}) +
        event({{"choices", "text"}, {"model", 7}}) + event({{"choices", {7}}}) +
        event({{"choices", {{{"delta", "text"}, {"finish_reason", 7}}}}, {"error", nullptr}}) +
        event(chunk({{"content", 7}, {"refusal", nullptr}}));
    OpenRouterRig rig;
    const ModelAnswer answer =
        rig.send(answerReply(noise + textChunk("{") + noise + textChunk("}") + noise + answerEnd("stop")));
    CHECK(answer.text == "{}");
    CHECK(answer.model == kOpus);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The answer names the model that wrote it") {
    OpenRouterRig rig;
    const std::string dated = "anthropic/claude-sonnet-5.6-20261221";
    SECTION("the chunks name it") {
        const std::string body = event(chunk({{"content", "{}"}}, nullptr, dated)) +
                                 event(chunk({{"content", ""}}, "stop", dated)) + kDone;
        CHECK(rig.send(answerReply(body), kSonnet).model == dated);
    }
    SECTION("no chunk names it") {
        Json only = chunk({{"content", "{}"}}, "stop");
        only.erase("model");
        CHECK(rig.send(answerReply(event(only) + kDone), kSonnet).model == kSonnet);
    }
}

TEST_CASE("An answer is complete without the usage and the end mark") {
    OpenRouterRig rig;
    const std::string body = textChunk("{}") + event(chunk({{"content", ""}}, "stop"));
    CHECK(rig.send(answerReply(body)).text == "{}");
}

TEST_CASE("An answer that is not complete is an error, and the connection is good") {
    const auto [reason, part] = GENERATE(table<std::string, std::string>(
        {{"content_filter", "refused"}, {"length", "too long"}, {"tool_calls", "tool_calls"}}));
    // A model can use all of its tokens for its thoughts, so the text can be empty.
    const std::string text = GENERATE("{\"a\":", "");
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send(answerReply(message(text, reason)));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, part));
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("A refusal in the words of the model is an error, and its text stays out of the message") {
    const std::string reason = GENERATE("stop", "content_filter");
    OpenRouterRig rig;
    const std::string body =
        event(chunk({{"content", ""}, {"refusal", "I cannot make a warm pad."}})) + answerEnd(reason);
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text.empty());
    CHECK(answer.error == "The model refused this request for safety reasons. Change the prompt.");
    CHECK(rig.state() == ConnectionState::connected);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("An empty answer gets one more try") {
    OpenRouterRig rig;
    rig.transport->add(answerReply(message("")));
    SECTION("the second try works") {
        const ModelAnswer answer = rig.send(answerReply(message("{}")));
        CHECK(answer.text == "{}");
        CHECK(answer.isRepeated);
    }
    SECTION("the second try is empty also") {
        CHECK(contains(rig.send(answerReply(message(""))).error, "empty"));
        CHECK(rig.state() == ConnectionState::connected);
    }
    CHECK(rig.requestCount() == 2);
}

TEST_CASE("A stream that stops before its end is an error") {
    const std::string start = kProcessing + textChunk(kAnswer);
    const std::string last = event(chunk({{"content", ""}}, "stop"));
    const std::string body = GENERATE_COPY(std::string(), kProcessing, start, start + kDone,
                                           start + last.substr(0, last.size() - 1),
                                           std::string("<html>Sign in</html>"), std::string("{}"));
    CAPTURE(body);
    OpenRouterRig rig;
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "before the end"));
    CHECK(rig.state() == ConnectionState::error);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("The provider stops an answer that is larger than 32 MB") {
    OpenRouterRig rig;
    rig.transport->setPieceSize(100'000);
    const std::string answer = message("{}");
    // Many models send a chunk of some hundred bytes for each token, so 4 MB is not sufficient.
    const auto bodyOfSize = [&](std::size_t size) {
        return ":" + std::string(size - answer.size() - 3, 'x') + "\n\n" + answer;
    };
    SECTION("exactly 32 MB is good") {
        const std::string body = bodyOfSize(32'000'000);
        REQUIRE(body.size() == 32'000'000);
        CHECK(rig.send(answerReply(body)).text == "{}");
    }
    SECTION("more is an error, and the token of the caller is not cancelled") {
        const ModelAnswer tooLarge = rig.send(answerReply(bodyOfSize(33'000'000)));
        CHECK(tooLarge.text.empty());
        CHECK(contains(tooLarge.error, "too large"));
        CHECK(rig.transport->sentBytes() <= 32'100'000);
        CHECK_FALSE(rig.token.isCancelled());
        CHECK(rig.state() == ConnectionState::error);
    }
}
