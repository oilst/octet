#include "ClaudeTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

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
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(message(kAnswer)));
    CHECK(answer.text == kAnswer);
    CHECK(answer.error.empty());
    CHECK(answer.model == "claude-opus-5-6");
    CHECK_FALSE(answer.isRepeated);
    CHECK(rig.provider.status() == ConnectionStatus{ConnectionState::connected, {}});
}

TEST_CASE("A stream can be cut at any byte") {
    const std::string lineEnd = GENERATE("\n", "\r\n");
    const std::size_t pieceSize = GENERATE(1u, 2u, 3u, 7u, 64u);
    const std::string body = ": a comment\n\n" + messageStart("claude-opus-5-6") + event({{"type", "ping"}}) +
                             blockStart(0, {{"type", "thinking"}, {"thinking", ""}}) +
                             blockDelta(0, {{"type", "thinking_delta"}, {"thinking", "hidden"}}) +
                             blockDelta(0, {{"type", "signature_delta"}, {"signature", "abc"}}) +
                             blockStop(0) + textBlock(1, kAnswer) + messageEnd("end_turn");
    ClaudeRig rig;
    rig.transport->setPieceSize(pieceSize);
    const ModelAnswer answer = rig.send(answerReply(withLineEnd(body, lineEnd)));
    CHECK(answer.error.empty());
    CHECK(answer.text == kAnswer);
}

TEST_CASE("An event can have its data in more than one line") {
    const std::string delta = "event: content_block_delta\n"
                              "data: {\"type\":\"content_block_delta\",\"index\":0,\n"
                              "data:\"delta\":{\"type\":\"text_delta\",\n"
                              "data: \"text\":\"{}\"}}\n\n";
    const std::string body = messageStart("m") + blockStart(0, {{"type", "text"}, {"text", ""}}) + delta +
                             blockStop(0) + messageEnd("end_turn");
    ClaudeRig rig;
    CHECK(rig.send(answerReply(body)).text == "{}");
}

TEST_CASE("Unknown and damaged events do not change the answer") {
    const std::string noise = event({{"type", "event_of_the_future"}, {"delta", {{"text", "x"}}}}) +
                              "data: this is not JSON\n\n" + "data: [1,2]\n\n" + "data: {\"type\":7}\n\n" +
                              "data:\n\n" + "id: 7\nretry: 10\n\n" +
                              blockDelta(0, {{"type", "text_delta"}, {"text", 7}}) +
                              event({{"type", "content_block_delta"}, {"delta", "text"}}) +
                              event({{"type", "message_delta"}, {"usage", {{"iterations", {1, "a"}}}}});
    const std::string body =
        noise + messageStart("m") + noise + textBlock(0, "{}") + noise + messageEnd("end_turn");
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text == "{}");
    CHECK(answer.model == "m");
}

TEST_CASE("The answer is the last text block") {
    const std::string body =
        messageStart("m") + textBlock(0, "I start now.") + textBlock(1, "{\"a\":1}") + messageEnd("end_turn");
    ClaudeRig rig;
    CHECK(rig.send(answerReply(body)).text == "{\"a\":1}");
}

TEST_CASE("The answer names the model that wrote it") {
    const std::string first = "claude-fable-5-2";
    const std::string second = "claude-opus-5";
    const Json usage = {
        {"iterations",
         {{{"type", "message"}, {"model", first}}, {{"type", "fallback_message"}, {"model", second}}}}};
    ClaudeRig rig;

    SECTION("the start of the message names it") {
        const std::string body = messageStart(second) + fallbackBlock(0, first, second) + textBlock(1, "{}") +
                                 messageEnd("end_turn");
        CHECK(rig.send(answerReply(body), first).model == second);
    }
    SECTION("a fallback block in the content names it") {
        const std::string body = messageStart(first) + textBlock(0, "{\"a\":") +
                                 fallbackBlock(1, first, second) + textBlock(2, "{\"b\":2}") +
                                 messageEnd("end_turn");
        const ModelAnswer answer = rig.send(answerReply(body), first);
        CHECK(answer.model == second);
        CHECK(answer.text == "{\"b\":2}");
    }
    SECTION("only the usage names it") {
        const std::string body = messageStart(first) + textBlock(0, "{}") + messageEnd("end_turn", usage);
        CHECK(rig.send(answerReply(body), first).model == second);
    }
    SECTION("no event names a model") {
        const std::string body =
            event({{"type", "message_start"}}) + textBlock(0, "{}") + messageEnd("end_turn");
        CHECK(rig.send(answerReply(body), first).model == first);
    }
}

TEST_CASE("A fallback model can continue the text of the first model") {
    const std::string body = messageStart("a") + textBlock(0, "{\"title\":\"Wa") +
                             fallbackBlock(1, "a", "b") + textBlock(2, "rm\"}") + messageEnd("end_turn");
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text == "{\"title\":\"Warm\"}");
    CHECK(answer.model == "b");
}

TEST_CASE("An answer that is not complete is an error, and the connection is good") {
    const auto [reason, part] = GENERATE(table<std::string, std::string>(
        {{"refusal", "refused"}, {"max_tokens", "too long"}, {"pause_turn", "pause_turn"}}));
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(message("{\"a\":", reason)));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, part));
    CHECK(rig.state() == ConnectionState::connected);
    CHECK(rig.requestCount() == 1);
}

TEST_CASE("An answer without text is an error") {
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(messageStart("m") + messageEnd("end_turn")));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "empty"));
}

TEST_CASE("A stream that stops before its end is an error") {
    const std::string complete = message(kAnswer);
    const std::string end = event({{"type", "message_stop"}});
    const std::string body =
        GENERATE_COPY(std::string(), complete.substr(0, complete.size() - end.size()),
                      complete.substr(0, complete.size() - 1), std::string("<html>Sign in</html>"));
    ClaudeRig rig;
    const ModelAnswer answer = rig.send(answerReply(body));
    CHECK(answer.text.empty());
    CHECK(contains(answer.error, "before the end"));
    CHECK(rig.state() == ConnectionState::error);
}

TEST_CASE("An answer in an incorrect format gets one more try") {
    ClaudeRig rig;
    const FakeReply wrong = answerReply(message("{\"a\":", "schema_enforcement_failed"));
    rig.transport->add(wrong);
    SECTION("the second try works") {
        const ModelAnswer answer = rig.send(answerReply(message("{}")));
        CHECK(answer.text == "{}");
        CHECK(answer.isRepeated);
    }
    SECTION("the second try fails also") {
        const ModelAnswer answer = rig.send(wrong);
        CHECK(answer.isRepeated);
        CHECK(answer.text.empty());
        CHECK(contains(answer.error, "format"));
        CHECK(rig.state() == ConnectionState::connected);
    }
    const auto requests = rig.transport->requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[0].body == requests[1].body);
}

TEST_CASE("The provider stops a body that is larger than 4 MB") {
    ClaudeRig rig;
    rig.transport->setPieceSize(100'000);
    const std::string start = messageStart("m");
    const std::string end = textBlock(0, "{}") + messageEnd("end_turn");
    // A comment line fills the body.
    const auto bodyOfSize = [&](std::size_t size) {
        return start + ":" + std::string(size - start.size() - end.size() - 3, 'x') + "\n\n" + end;
    };
    SECTION("exactly 4 MB is good") {
        const std::string body = bodyOfSize(4'000'000);
        REQUIRE(body.size() == 4'000'000);
        CHECK(rig.send(answerReply(body)).text == "{}");
    }
    SECTION("more is an error, and the token of the caller is not cancelled") {
        const ModelAnswer answer = rig.send(answerReply(bodyOfSize(9'000'000)));
        CHECK(answer.text.empty());
        CHECK(contains(answer.error, "too large"));
        CHECK(rig.transport->sentBytes() <= 4'100'000);
        CHECK_FALSE(rig.token.isCancelled());
        CHECK(rig.state() == ConnectionState::error);
    }
}
