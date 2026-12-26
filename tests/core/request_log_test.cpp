// The log of the requests to a model (F13): its limits, its texts, and the entries that the controller makes.
#include "FakeBackend.h"
#include "FakeClock.h"
#include "FakeProvider.h"
#include "octet/core/RequestLog.h"
#include "octet/core/SessionController.h"
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <set>
#include <thread>
#include <vector>

using namespace octet;
using namespace octet::test;
using Catch::Approx;

namespace {

ModelRequest makeRequest(std::string prompt, std::string model = "fake-model") {
    ModelRequest request;
    request.system = "The instructions";
    request.schema = "{}";
    request.prompt = std::move(prompt);
    request.model = std::move(model);
    return request;
}

std::size_t textBytes(const RequestLog::Entries& entries) {
    std::set<const std::string*> texts;
    std::size_t bytes = 0;
    for (const auto& entry : entries)
        for (const auto* text : {entry->instructions.get(), entry->schema.get(), entry->prompt.get(),
                                 &entry->answer, &entry->error})
            if (texts.insert(text).second)
                bytes += text->size();
    return bytes;
}

/// A controller with one track, a fake model and a log.
struct Rig {
    Rig() {
        registry.add(std::make_unique<FakeBackend>("fake"));
        engine.prepare(48000.0, 512);
        controller = std::make_unique<SessionController>(registry, engine, FakeClock::now);
        controller->setProvider(provider, "fake-model");
        controller->setRequestLog(log);
        controller->setPrompt(id(), "warm pad");
    }
    std::uint64_t id() const { return controller->session().tracks.front().id; }
    void answerNames() { provider->answer(R"({"prompt":"warm pad","replaced":false})"); }
    template <typename Condition> bool runUntil(Condition condition) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!condition()) {
            if (std::chrono::steady_clock::now() > end)
                return false;
            controller->update();
            std::this_thread::yield();
        }
        return true;
    }
    bool finish() {
        return runUntil([&] { return !controller->hasPendingChange(); });
    }
    /// The state of the newest entry.
    RequestState state() const {
        const auto entries = log->entries();
        return entries.empty() ? RequestState::working : entries.back()->state;
    }

    BackendRegistry registry;
    std::shared_ptr<FakeProvider> provider = std::make_shared<FakeProvider>();
    std::shared_ptr<RequestLog> log = std::make_shared<RequestLog>(FakeClock::now);
    Engine engine{FakeClock::now};
    std::unique_ptr<SessionController> controller;
};

} // namespace

TEST_CASE("An entry has the texts, the model and the duration (F13)") {
    RequestLog log(FakeClock::now);
    FakeProvider provider;
    const auto before = log.revision();
    const auto number = log.begin({RequestStep::repair, 3, "Bass"}, provider, makeRequest("Write a bass"));
    CHECK(log.revision() != before);
    const auto working = log.entries().front();
    CHECK(working->number == number);
    CHECK(working->state == RequestState::working);
    CHECK(working->source.step == RequestStep::repair);
    CHECK(working->source.trackNumber == 3);
    CHECK(working->source.trackTitle == "Bass");
    CHECK(working->startedAt > 0);
    CHECK(working->provider == "Fake provider");
    CHECK(working->model == "Fake Model");
    CHECK(*working->instructions == "The instructions");
    CHECK(*working->schema == "{}");
    CHECK(*working->prompt == "Write a bass");
    CHECK(working->clipSeconds == 0.0);

    FakeClock::moveSeconds(2.5);
    CHECK(log.seconds(*working) == Approx(2.5));
    log.finish(number, provider, {"The answer", {}, "exact-model"}, false);
    FakeClock::moveSeconds(1.0);
    const auto finished = log.entries().front();
    CHECK(working->state == RequestState::working); // an entry never changes
    CHECK(finished->state == RequestState::answer);
    CHECK(finished->answer == "The answer");
    CHECK(finished->model == "exact-model"); // the provider told it
    CHECK(log.seconds(*finished) == Approx(2.5));
    CHECK(finished->prompt == working->prompt); // no copy
}

TEST_CASE("A model without a name has its id, and the default model has a name (F13)") {
    RequestLog log;
    FakeProvider provider;
    log.begin({}, provider, makeRequest("a", "unknown-model"));
    log.begin({}, provider, makeRequest("b", ""));
    CHECK(log.entries()[0]->model == "unknown-model");
    CHECK(log.entries()[1]->model == "Default model");
}

TEST_CASE("The log keeps the last 50 requests, and the same instructions one time (F13)") {
    RequestLog log;
    FakeProvider provider;
    std::uint64_t first = 0;
    for (int i = 0; i < 60; ++i) {
        const auto number = log.begin({}, provider, makeRequest(std::to_string(i)));
        first = i == 0 ? number : first;
        if (i > 0)
            log.finish(number, provider, {"answer", {}, {}}, false);
    }
    const auto entries = log.entries();
    REQUIRE(entries.size() == RequestLog::kMaxEntries);
    CHECK(*entries.front()->prompt == "10");
    CHECK(*entries.back()->prompt == "59");
    CHECK(entries.front()->instructions == entries.back()->instructions);
    CHECK(entries.front()->schema == entries.back()->schema);
    const auto revision = log.revision();
    log.finish(first, provider, {"too late", {}, {}}, false); // its entry is gone
    CHECK(log.revision() == revision);
}

TEST_CASE("The texts of the log have 32 MB at most (F13)") {
    RequestLog log;
    FakeProvider provider;
    const std::string large(5'000'000, 'x');
    for (int i = 0; i < 5; ++i)
        log.finish(log.begin({}, provider, makeRequest(large)), provider, {large, {}, {}}, false);
    const auto entries = log.entries();
    CHECK(entries.size() == 3);
    CHECK(textBytes(entries) <= RequestLog::kMaxTextBytes);
    CHECK(entries.back()->number == 5); // the oldest ones went first
}

TEST_CASE("Clear removes all requests that do not work (F13)") {
    RequestLog log;
    FakeProvider provider;
    log.finish(log.begin({}, provider, makeRequest("done")), provider, {"answer", {}, {}}, false);
    const auto working = log.begin({}, provider, makeRequest("working"));
    log.finish(log.begin({}, provider, makeRequest("cancelled")), provider, {{}, "Stop", {}}, true);
    log.clear();
    REQUIRE(log.entries().size() == 1);
    CHECK(*log.entries().front()->prompt == "working");
    log.finish(working, provider, {{}, "No network", {}}, false);
    CHECK(log.entries().front()->state == RequestState::error);
    CHECK(log.entries().front()->error == "No network");
}

TEST_CASE("An entry with an audio clip has its length, but no samples (F13, F5)") {
    RequestLog log;
    FakeProvider provider;
    auto request = makeRequest("with audio");
    request.clip = std::make_shared<AudioClip>(AudioClip{std::string(44 + 88200 * 3 / 2, 'S')});
    log.begin({}, provider, request);
    const auto entry = log.entries().front();
    CHECK(entry->clipSeconds == Approx(1.5));
    CHECK(textBytes(log.entries()) < 100);
    CHECK(request.clip.use_count() == 1);
}

TEST_CASE("Many threads use the log at the same time (F13)") {
    RequestLog log;
    std::atomic<int> numWriters{8};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
        threads.emplace_back([&, t] {
            FakeProvider provider;
            for (int i = 0; i < 200; ++i) {
                const std::string text(static_cast<std::size_t>(i % 5) * 200'000, 'a');
                const auto number = log.begin({RequestStep::write, t + 1, "Track"}, provider,
                                              makeRequest(std::to_string(i) + text));
                log.finish(number, provider, {text, {}, {}}, i % 7 == 0);
            }
            --numWriters;
        });
    bool isInLimits = true;
    while (numWriters > 0) {
        const auto entries = log.entries();
        isInLimits &= entries.size() <= RequestLog::kMaxEntries;
        isInLimits &= textBytes(entries) <= RequestLog::kMaxTextBytes;
        for (std::size_t i = 1; i < entries.size(); ++i)
            isInLimits &= entries[i - 1]->number < entries[i]->number;
        for (const auto& entry : entries)
            isInLimits &= log.seconds(*entry) >= 0.0;
        if (log.revision() % 50 == 0)
            log.clear();
    }
    for (auto& thread : threads)
        thread.join();
    CHECK(isInLimits);
    for (const auto& entry : log.entries())
        CHECK(entry->state != RequestState::working);
}

TEST_CASE("The space in a JSON text changes, but not its values (F13)") {
    CHECK(indentedJson(R"({"a":1.50,"b":[ ],"c":{"d":"x,\"[y"},"e":[1,{}]})") ==
          "{\n  \"a\": 1.50,\n  \"b\": [],\n  \"c\": {\n    \"d\": \"x,\\\"[y\"\n  },\n  \"e\": [\n    1,\n"
          "    {}\n  ]\n}");
    CHECK(indentedJson("\"a\\\\\"") == "\"a\\\\\"");
    CHECK(indentedJson("") == "");
    CHECK(indentedJson("{\"a\":") == "{\"a\":");
    CHECK(indentedJson("Here is it: {\"a\":1}") == "Here is it: {\"a\":1}");
    CHECK(indentedJson("{\"a\":\"\xff\"}") == "{\"a\":\"\xff\"}"); // not UTF-8, so not JSON
    const std::string deep = std::string(20'000, '[') + std::string(20'000, ']');
    CHECK(indentedJson(deep).size() < 40'000 * 35);
}

TEST_CASE("A hostile JSON text does not become much longer (F13)") {
    const std::string deep = std::string(2'000'000, '[') + std::string(2'000'000, ']');
    CHECK(indentedJson(deep) == deep);
    // Short enough at first, but not with its indents.
    const std::string half = std::string(500'000, '[') + std::string(500'000, ']');
    CHECK(indentedJson(half) == half);
    std::string flat = "[0";
    while (flat.size() < 1'500'000)
        flat += ",0";
    flat += "]";
    CHECK(indentedJson(flat) == flat);
}

// --- the controller ---

TEST_CASE("Each step of a generation gives one entry (F13, G11)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer("This is not a track.");
    rig.provider->answer(writePart(FakeBackend::makePart("Pad"), ""));
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    auto entries = rig.log->entries();
    REQUIRE(entries.size() == 3);
    CHECK(entries[0]->source.step == RequestStep::names);
    CHECK(entries[1]->source.step == RequestStep::write);
    CHECK(entries[2]->source.step == RequestStep::repair);
    const auto requests = rig.provider->requests();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        CHECK(entries[i]->source.trackNumber == 1);
        CHECK(entries[i]->source.trackTitle.empty()); // the track had no sound
        CHECK(entries[i]->state == RequestState::answer);
        CHECK(entries[i]->model == "Fake Model");
        CHECK(*entries[i]->prompt == requests[i].prompt);
        CHECK(*entries[i]->instructions == requests[i].system);
        CHECK(*entries[i]->schema == requests[i].schema);
    }
    CHECK(entries[1]->answer == "This is not a track.");
    CHECK(entries[1]->instructions == entries[2]->instructions);

    rig.provider->answerError("No network");
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    entries = rig.log->entries();
    REQUIRE(entries.size() == 4);
    CHECK(entries[3]->source.trackTitle == "Pad");
    CHECK(entries[3]->state == RequestState::error);
    CHECK(entries[3]->error == "No network");
}

TEST_CASE("A cancelled request ends its entry (F13, G10)") {
    Rig rig;
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    CHECK(rig.state() == RequestState::working);
    FakeClock::moveSeconds(3.0);
    rig.controller->cancelWork(rig.id());
    REQUIRE(rig.runUntil([&] { return rig.state() != RequestState::working; }));
    CHECK(rig.state() == RequestState::cancelled);
    CHECK(rig.log->entries().back()->seconds == Approx(3.0));
}

TEST_CASE("An exception of a provider ends its entry with an error (F13)") {
    Rig rig;
    rig.provider->throwNext();
    rig.controller->generate(rig.id());
    REQUIRE(rig.finish());
    CHECK(rig.state() == RequestState::error);
    CHECK(rig.log->entries().back()->error ==
          "The model provider had an error: The fake provider threw.");
}

TEST_CASE("A controller that ends also ends the entries, and without a log nothing changes (F13)") {
    Rig rig;
    rig.controller->generate(rig.id());
    REQUIRE(rig.provider->waitForRequests(1));
    rig.controller = nullptr;
    CHECK(rig.state() == RequestState::cancelled);

    Rig other;
    other.controller->setRequestLog(nullptr);
    other.answerNames();
    other.provider->answer(writePart(FakeBackend::makePart("Pad"), ""));
    other.controller->generate(other.id());
    REQUIRE(other.finish());
    CHECK(other.controller->session().tracks.front().current()->part.title == "Pad");
    CHECK(other.log->entries().empty());
}
