// The measurement of a model provider (Q3, Q4) with a fake provider, and with the real or a fake backend.
#include "ClipFile.h"
#include "FakeBackend.h"
#include "FakeProvider.h"
#include "ModelAnswer.h"
#include "FakeTransport.h"
#include "ProviderMeasurement.h"
#include "octet/core/WavFile.h"
#include "octet/core/PartJson.h"
#include "octet/csound/CsoundBackend.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <unistd.h>
#include <utility>

using namespace octet;
using namespace octet::test;
using Check = MeasuredTrack::Check;
using Json = nlohmann::json;

namespace {

BackendRegistry& registry() {
    static BackendRegistry instance;
    if (instance.all().empty())
        instance.add(makeCsoundBackend());
    return instance;
}

std::string readFile(const std::filesystem::path& path) {
    std::ostringstream text;
    text << std::ifstream(path).rdbuf();
    return text.str();
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

/// An answer that passes the check, with 16 knobs that change the sound (F7).
Json goodPart() {
    return Json::parse(readFile(OCTET_SOURCE_DIR "/tests/integration/answer.json"));
}
Json brokenPart() {
    Json part = goodPart();
    part["voice"] = "aL noSuchOpcode 1\naR = aL";
    return part;
}
/// The code still uses the knob, but its value does not change the sound.
Json withSilentKnob(Json part, const std::string& knob) {
    std::string fx = part["fx"];
    const std::string constant = "(0.4 + 0 * " + knob + ")";
    for (std::size_t at = fx.find(knob); at != std::string::npos; at = fx.find(knob, at + constant.size()))
        fx.replace(at, knob.size(), constant);
    part["fx"] = fx;
    return part;
}

/// The title of a part tells how many of its knobs do nothing. Such a part passes the check and plays (K7).
class SilentKnobBackend final : public FakeBackend {
public:
    CheckResult check(const CheckRequest& request) override {
        CheckResult result = FakeBackend::check(request);
        const std::string& title = request.part.title;
        if (title == "Broken") {
            result.ok = false;
            result.error = "Line 3: unknown opcode";
        }
        const auto effectIf = [](bool isAudible) {
            return isAudible ? KnobEffect::audible : KnobEffect::silent;
        };
        result.knobEffects[0] = effectIf(title == "Good");
        result.knobEffects[13] = effectIf(title != "Two silent");
        return result;
    }
};

/// A provider that wrote these answers two times, because the first one had no usable format.
class RepeatingProvider final : public FakeProvider {
public:
    explicit RepeatingProvider(std::set<std::size_t> repeated) : repeated_(std::move(repeated)) {}
    ModelAnswer send(const ModelRequest& request, CancelToken& token) override {
        const std::size_t index = requests().size();
        ModelAnswer answer = FakeProvider::send(request, token);
        answer.isRepeated = repeated_.contains(index);
        return answer;
    }

private:
    const std::set<std::size_t> repeated_;
};

std::vector<PromptRow> makeRows(int count) {
    std::vector<PromptRow> rows;
    for (int i = 1; i <= count; ++i)
        rows.push_back(
            {"0" + std::to_string(i), "chords", 90.0, {0, ScaleType::minor}, "dub chords", "known.tsv"});
    return rows;
}

struct Rig {
    void answerNames() { provider->answer(R"({"prompt":"dub chords","replaced":false})"); }
    MeasureResult run(int count, int parallel = 1) {
        const auto used = meter ? meterProvider(provider, meter) : std::shared_ptr<ModelProvider>(provider);
        return measureProvider(*backends, used, makeRows(count), {"fake-model", parallel, meter},
                               [&](const MeasuredTrack& track) { seen.push_back(track.row.number); });
    }
    MeasuredTrack runOne() {
        auto result = run(1);
        REQUIRE(result.tracks.size() == 1);
        CHECK(result.stopReason.empty());
        return std::move(result.tracks.front());
    }

    BackendRegistry* backends = &registry();
    std::shared_ptr<FakeProvider> provider = std::make_shared<FakeProvider>();
    std::shared_ptr<RequestMeter> meter; // null: no limit
    std::vector<std::string> seen;
};

/// With the backend that finds silent knobs from the title of the part.
struct SilentKnobRig : Rig {
    SilentKnobRig() {
        ownBackends.add(std::make_unique<SilentKnobBackend>());
        backends = &ownBackends;
        answerNames();
    }
    static std::string part(const char* title) {
        return toAnswer(writePart(FakeBackend::makePart(title), ""));
    }
    void answerPart(const char* title) { provider->answer(part(title)); }

    BackendRegistry ownBackends;
};

MeasuredTrack makeTrack(const PromptRow& row, Check first, Check repair = Check::none) {
    MeasuredTrack track;
    track.row = row;
    track.first = first;
    track.repair = repair;
    track.plays = true;
    track.model = std::string(kGateModel) + "-20261101";
    track.secondsToFirst = 10.0;
    track.seconds = 20.0;
    return track;
}

/// The 60 prompts: the first `firstPasses` pass at once, and `passes` pass after the repair.
MeasuredRun makeGateRun(int firstPasses, int passes) {
    MeasuredRun run{std::string(kGateProvider), std::string(kGateModel), {}, {}};
    for (int i = 0; i < kGatePrompts; ++i) {
        PromptRow row;
        row.number = std::to_string(i + 1);
        row.file = i < 50 ? "known.tsv" : "new.tsv";
        run.rows.push_back(row);
        run.result.tracks.push_back(
            i < firstPasses ? makeTrack(row, Check::pass)
                            : makeTrack(row, Check::fail, i < passes ? Check::pass : Check::fail));
    }
    return run;
}

std::string problemOf(const std::vector<std::filesystem::path>& files) {
    try {
        readPromptFiles(files);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

} // namespace

TEST_CASE("A good first part counts as a pass without a repair (Q4)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(goodPart().dump(), "exact-model");
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == Check::pass);
    CHECK(track.repair == Check::none);
    CHECK(track.passes());
    CHECK(track.plays);
    CHECK(track.firstProblem.empty());
    CHECK(track.model == "exact-model");
    CHECK(parsePart(track.part).part->title == "Dub chords");
    REQUIRE(track.answers.size() == 2);
    CHECK(track.answers[1] == goodPart().dump());

    double sum = 0.0;
    for (const double seconds : track.phases)
        sum += seconds;
    CHECK(track.phases[static_cast<std::size_t>(WaitPhase::checking)] > 0.0);
    CHECK(track.phases[static_cast<std::size_t>(WaitPhase::repairing)] == 0.0);
    CHECK(track.secondsToFirst == track.seconds);
    CHECK(sum <= track.seconds + 1e-6);
    CHECK(sum > 0.9 * track.seconds);

    const auto requests = rig.provider->requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[1].model == "fake-model");
    CHECK(contains(requests[1].prompt, "90"));
    CHECK(contains(requests[1].prompt, "C minor"));
}

TEST_CASE("A repair request means that the first check failed (Q4, G6)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(brokenPart().dump());
    rig.provider->answer(goodPart().dump());
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == Check::fail);
    CHECK(track.repair == Check::pass);
    CHECK(track.passes());
    CHECK(track.plays);
    CHECK(contains(track.firstProblem, "noSuchOpcode"));
    CHECK_FALSE(contains(track.firstProblem, "YOUR PREVIOUS ANSWER"));
    CHECK_FALSE(contains(track.firstProblem, "previous answer was"));
    CHECK(track.answers.size() == 3);
    CHECK(track.phases[static_cast<std::size_t>(WaitPhase::repairing)] > 0.0);
    CHECK(track.secondsToFirst == track.seconds); // the first part never played
}

TEST_CASE("A part that fails two times does not play") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer("this is not JSON");
    rig.provider->answer(brokenPart().dump());
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == Check::fail);
    CHECK(track.repair == Check::fail);
    CHECK_FALSE(track.passes());
    CHECK_FALSE(track.plays);
    CHECK(track.part.empty());
    CHECK_FALSE(track.secondsToFirst);
    CHECK(contains(track.message, "noSuchOpcode"));
}

TEST_CASE("A knob without an effect is a failure of the first check (K7)") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(withSilentKnob(goodPart(), "kK10").dump());
    rig.provider->answer(goodPart().dump());
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == Check::fail);
    CHECK(contains(track.firstProblem, "Effects 2 (kK10, \"Dry/wet\") does not change the sound."));
    CHECK(track.firstSilentKnobs == std::array{0, 0, 1, 0});
    CHECK(track.lastSilentKnobs == std::array{0, 0, 0, 0});
    CHECK(track.repair == Check::pass);
    CHECK(track.plays);
    REQUIRE(track.secondsToFirst);
    CHECK(*track.secondsToFirst < track.seconds); // it played before the repair
    CHECK(parsePart(track.part).part->code == parsePart(goodPart().dump()).part->code);
}

TEST_CASE("A track that plays with a silent knob is not a pass (K7)") {
    SilentKnobRig rig;
    rig.answerPart("Two silent");
    std::string final = "Two silent";
    Check repair = Check::fail;
    SECTION("The repair is not better, so the first part stays") {
        rig.answerPart("Two silent");
    }
    SECTION("The repair is better, but one knob does nothing") {
        rig.answerPart("One silent");
        final = "One silent";
    }
    SECTION("The repair is good") {
        rig.answerPart("Good");
        final = "Good";
        repair = Check::pass;
    }
    SECTION("The repair fails the check") {
        rig.answerPart("Broken");
    }
    SECTION("The repair has no structure") {
        rig.provider->answer("nothing");
    }
    SECTION("The provider does not answer the repair") {
        rig.provider->answerError("No network.");
        repair = Check::none;
    }
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == Check::fail);
    CHECK(contains(track.firstProblem, "Filter 2 (kK14, \"Knob N\") does not change the sound."));
    CHECK(track.firstSilentKnobs == std::array{1, 0, 0, 1});
    CHECK(track.lastSilentKnobs == (final == "Two silent"   ? std::array{1, 0, 0, 1}
                                    : final == "One silent" ? std::array{1, 0, 0, 0}
                                                            : std::array{0, 0, 0, 0}));
    CHECK(track.repair == repair);
    CHECK(track.passes() == (repair == Check::pass));
    CHECK(track.plays);
    CHECK(parsePart(track.part).part->title == final);
    REQUIRE(track.secondsToFirst);
    CHECK(*track.secondsToFirst <= track.seconds); // equal if the repair ends before the next look
}

TEST_CASE("A repaired part with a silent knob is not a pass (K7)") {
    SilentKnobRig rig;
    rig.answerPart("Broken");
    rig.answerPart("One silent"); // the model corrects a part only one time
    const MeasuredTrack track = rig.runOne();
    CHECK(contains(track.firstProblem, "Line 3: unknown opcode"));
    CHECK(track.repair == Check::fail);
    CHECK(track.plays);
    CHECK(track.firstSilentKnobs == std::array{0, 0, 0, 0});
    CHECK(track.lastSilentKnobs == std::array{1, 0, 0, 0});
    CHECK(track.secondsToFirst == track.seconds);
}

TEST_CASE("An answer that the provider repeated for its format is not a first try (Q4)") {
    SilentKnobRig rig;
    std::string final = "Good";
    Check first = Check::fail;
    Check repair = Check::fail;
    std::string problem = "The first answer had no usable format.";
    const auto use = [&](std::set<std::size_t> repeated) {
        rig.provider = std::make_shared<RepeatingProvider>(std::move(repeated));
        rig.answerNames();
    };
    SECTION("The second answer is good, so it is the one repair") {
        use({1});
        rig.answerPart("Good");
        repair = Check::pass;
    }
    SECTION("The second answer fails the check, so the track needs two repairs") {
        use({1});
        rig.answerPart("Broken");
        rig.answerPart("Good");
        problem += " Line 3: unknown opcode";
    }
    SECTION("The second answer has a silent knob, so the track needs two repairs") {
        use({1});
        rig.answerPart("One silent");
        rig.answerPart("Good");
    }
    SECTION("The model wrote the repair two times") {
        use({2});
        rig.answerPart("Broken");
        rig.answerPart("Good");
        problem = "Line 3: unknown opcode";
    }
    SECTION("The answer without the names does not count") {
        use({0});
        rig.answerPart("Good");
        first = Check::pass;
        repair = Check::none;
        problem.clear();
    }
    const MeasuredTrack track = rig.runOne();
    CHECK(track.first == first);
    CHECK(track.repair == repair);
    CHECK(track.firstProblem.starts_with(problem));
    CHECK(track.firstProblem.empty() == problem.empty());
    CHECK(track.plays);
    CHECK(parsePart(track.part).part->title == final);
}

TEST_CASE("The run stops before the limit of the requests can cut a generation") {
    SilentKnobRig rig;
    rig.meter = std::make_shared<RequestMeter>(8);
    for (int i = 0; i < 2; ++i) {
        if (i > 0)
            rig.answerNames();
        rig.answerPart("One silent");
        rig.answerPart("Good");
    }
    const MeasureResult result = rig.run(5);
    CHECK(result.tracks.size() == 2); // two requests are left, but a prompt can need three
    CHECK(rig.provider->requests().size() == 6);
    CHECK_FALSE(rig.meter->hasRefused());
    CHECK_FALSE(result.isComplete());
    CHECK(contains(result.stopReason, "limit of 8 requests"));
}

TEST_CASE("Prompts at the same time stay below the limit of the requests") {
    Rig rig;
    rig.meter = std::make_shared<RequestMeter>(9);
    Json answer = goodPart();
    answer["prompt"] = "dub chords";
    answer["replaced"] = false;
    for (int i = 0; i < 10; ++i)
        rig.provider->answer(answer.dump());
    const MeasureResult result = rig.run(5, 4);
    // After four prompts with two requests, one request is left.
    CHECK(result.tracks.size() == 4);
    CHECK(rig.meter->sent() == 8);
    CHECK_FALSE(result.isComplete());
}

TEST_CASE("The exact number of requests is sufficient") {
    Rig rig;
    rig.meter = std::make_shared<RequestMeter>(kMaxRequestsPerPrompt);
    rig.answerNames();
    rig.provider->answer(brokenPart().dump());
    rig.provider->answer(goodPart().dump());
    CHECK(rig.run(1).isComplete());
    CHECK(rig.meter->sent() == kMaxRequestsPerPrompt);
}

TEST_CASE("A run that the limit cuts in a generation is not complete") {
    Rig rig;
    rig.meter = std::make_shared<RequestMeter>(4);
    CHECK(rig.meter->take()); // for example a request that the provider repeated
    rig.answerNames();
    rig.provider->answer(brokenPart().dump());
    rig.provider->answer(goodPart().dump());
    SECTION("after the start") {
        const auto meter = rig.meter;
        // Two meters count each request two times, as for a provider that repeats each request.
        const auto result =
            measureProvider(registry(), meterProvider(meterProvider(rig.provider, meter), meter), makeRows(1),
                            {"", 1, meter}, [](const MeasuredTrack&) {});
        CHECK(meter->sent() == 4);
        CHECK(meter->hasRefused());
        CHECK_FALSE(result.isComplete());
        CHECK(rig.provider->requests().size() == 1);
    }
    SECTION("not without a repeated request") {
        CHECK(rig.run(1).isComplete());
    }
}

TEST_CASE("The transport counts each request to a model and reads its tokens") {
    const auto network = std::make_shared<FakeTransport>();
    const auto meter = std::make_shared<RequestMeter>(3);
    const auto transport = meterTransport(network, meter);
    network->setPieceSize(7);
    CancelToken token;
    std::string body;
    const auto send = [&](const char* method) {
        body.clear();
        return transport->send(
            {method, "https://example.com", {}, {}}, [&](std::string_view piece) { body += piece; }, token);
    };

    network->add({200, "{}", {}, {}});
    CHECK(send("GET").status == 200); // a look at the key does not go to a model
    CHECK(meter->sent() == 0);

    const std::string claude =
        "event: message_start\n"
        R"(data: {"type":"message_start","message":{"model":"big","usage":{"input_tokens":12,"cache_creation_input_tokens":0,"cache_read_input_tokens":9000,"output_tokens":1}}})"
        "\n\n"
        R"(data: {"type":"content_block_delta","delta":{"type":"text_delta","text":"\"usage\" of a \"model\""}})"
        "\n\n"
        R"(data: {"type":"message_delta","usage":{"output_tokens":700}})"
        "\n\n";
    network->add({200, claude, {}, {}});
    CHECK(send("POST").status == 200);
    CHECK(body == claude);
    network->add(
        {200,
         R"(data: {"model":"big","choices":[{"delta":{"content":"x"}}],"usage":null})"
         "\n\n"
         R"(data: {"model":"big","usage":{"prompt_tokens":100,"completion_tokens":50,"cost":0.25,"prompt_tokens_details":{"cached_tokens":60}}})"
         "\n\ndata: [DONE]\n\n",
         {},
         {}});
    CHECK(send("POST").status == 200);
    network->add({529, R"({"type":"error","usage":[],"model":3})", {}, {}});
    CHECK(send("POST").status == 529);
    CHECK(meter->sent() == 3);
    CHECK_FALSE(meter->hasRefused());

    const HttpResponse refused = send("POST");
    CHECK(refused.status == 0);
    CHECK(contains(refused.error, "limit of 3 requests"));
    CHECK(meter->hasRefused());
    CHECK(network->requests().size() == 4); // with the GET

    REQUIRE(meter->tokens().size() == 1);
    const TokenUse use = meter->tokens().at("big");
    CHECK(use.input == 52);
    CHECK(use.cacheRead == 9060);
    CHECK(use.output == 750);
    CHECK(use.dollars == 0.25);
    CHECK(contains(describe(*meter), "Requests: 3. The limit was 3."));
    CHECK(contains(describe(*meter), "Tokens of big: input 52"));
    CHECK(contains(describe(*meter), "0.25 dollars"));
    CHECK(contains(describe(RequestMeter(5)), "did not tell the number of tokens"));
}

TEST_CASE("The run stops when the provider needs the user") {
    Rig rig;
    rig.answerNames();
    rig.provider->answer(goodPart().dump());
    rig.provider->setStatus({ConnectionState::notSignedIn, "Sign in again."});
    rig.provider->answerError("The key is not valid.");
    const MeasureResult result = rig.run(5);
    CHECK(result.stopReason == "Sign in again.");
    REQUIRE(result.tracks.size() == 2);
    CHECK(result.tracks[0].first == Check::pass); // a track with a part never stops the run
    CHECK(result.tracks[1].first == Check::none);
    CHECK(contains(result.tracks[1].message, "The key is not valid."));
    CHECK(rig.provider->requests().size() == 3);
}

TEST_CASE("The run stops after three prompts without an answer") {
    Rig rig;
    rig.provider->setStatus({ConnectionState::error, "No network."});
    for (int i = 0; i < 3; ++i)
        rig.provider->answerError("No network.");
    const MeasureResult result = rig.run(5);
    CHECK(result.tracks.size() == 3);
    CHECK(contains(result.stopReason, "3 prompts in sequence"));
    CHECK(rig.provider->requests().size() == 3);
}

TEST_CASE("Prompts at the same time give their results in the sequence of the rows") {
    // The answers go to the requests in their sequence, so all requests get an answer that works for all.
    Rig rig;
    Json answer = goodPart();
    answer["prompt"] = "dub chords";
    answer["replaced"] = false;
    for (int i = 0; i < 10; ++i)
        rig.provider->answer(answer.dump());
    const MeasureResult result = rig.run(5, 4);
    REQUIRE(result.tracks.size() == 5);
    for (std::size_t i = 0; i < result.tracks.size(); ++i) {
        CHECK(result.tracks[i].row.number == "0" + std::to_string(i + 1));
        CHECK(result.tracks[i].first == Check::pass);
    }
    CHECK(rig.seen.size() == 5);
}

TEST_CASE("The summary has the rates and both times") {
    std::vector<MeasuredTrack> tracks;
    for (int i = 0; i < 10; ++i) {
        tracks.push_back(makeTrack({}, i < 8 ? Check::pass : Check::fail, i < 8 ? Check::none : Check::pass));
        tracks.back().secondsToFirst = 10.0 - i; // not sorted
        tracks.back().seconds = 20.0 - i;
    }
    MeasuredTrack silent = makeTrack({}, Check::none);
    silent.plays = false;
    silent.seconds = 500.0; // it does not count for the times
    tracks.push_back(silent);
    const MeasureSummary summary = summarize(tracks);
    CHECK(summary.count == 11);
    CHECK(summary.firstPasses == 8);
    CHECK(summary.passes == 10);
    CHECK(summary.playing == 10);
    CHECK(summary.withoutAnswer == 1);
    CHECK(summary.toFirst.median == 5.5);
    CHECK(summary.toFirst.slow == 9.0);
    CHECK(summary.toEnd.median == 15.5);
    CHECK(summary.toEnd.slow == 19.0);
    CHECK_FALSE(summarize({}).meetsTargets());
}

TEST_CASE("The gate needs 80 percent on the first try and 95 percent after one repair (Q4)") {
    CHECK(passesGate(makeGateRun(48, 57)));
    CHECK_FALSE(passesGate(makeGateRun(47, 60)));
    CHECK_FALSE(passesGate(makeGateRun(48, 56)));
    CHECK(contains(describe(makeGateRun(48, 57)), "without the time: passed."));
    CHECK(contains(describe(makeGateRun(47, 60)), "without the time: not passed."));

    MeasuredRun slow = makeGateRun(60, 60);
    for (MeasuredTrack& track : slow.result.tracks)
        track.seconds = 140.0;
    CHECK(passesGate(slow)); // the time is not a part of the gate
    CHECK(contains(describe(slow), "140.0 s"));
}

TEST_CASE("A track of a different model is a failure for the gate, but not in the rates") {
    MeasuredRun run = makeGateRun(60, 60);
    const auto useOtherModel = [&](int count) {
        for (int i = 0; i < count; ++i)
            run.result.tracks[static_cast<std::size_t>(i)].model = "claude-sonnet-5-6";
    };
    SECTION("three of 60 are permitted") {
        useOtherModel(3);
        CHECK(passesGate(run));
        CHECK(contains(describe(run), "without the time: passed."));
    }
    SECTION("four of 60 are too many") {
        useOtherModel(4);
        CHECK_FALSE(passesGate(run));
        CHECK(contains(describe(run), "without the time: not passed."));
        CHECK(contains(describe(run), "different model than the selected one: 4."));
        CHECK(contains(describe(run), "The gate counts them as failures."));
    }
    CHECK(contains(describe(run), " 60 of 60 (100 %) "));
}

TEST_CASE("A run that is not complete or has other conditions never passes the gate") {
    MeasuredRun run = makeGateRun(60, 60);
    std::string reason;
    SECTION("a limit stopped it") {
        run.result.tracks.pop_back();
        run.result.stopReason = "The limit of 100 requests stopped the run.";
        reason = "The run is not complete.";
        CHECK(contains(describe(run), "THE RUN IS NOT COMPLETE: 59 of 60 prompts. The limit of 100"));
        CHECK(contains(describe(run), "9 of 10 "));
    }
    SECTION("a limit cut the last track") {
        run.result.stopReason = "The limit of 100 requests stopped the run.";
        reason = "The run is not complete.";
    }
    SECTION("fewer prompts") {
        run.rows.pop_back();
        run.result.tracks.pop_back();
        reason = "all 60 prompts";
    }
    SECTION("a different model") {
        run.model = "claude-haiku-5-5";
        reason = "Claude Opus 5.6";
    }
    SECTION("a different provider") {
        run.provider = "openrouter";
        reason = "through the Claude API";
    }
    CHECK_FALSE(passesGate(run));
    CHECK(contains(describe(run), "without the time: not passed. "));
    CHECK(contains(describe(run), reason));
}

TEST_CASE("The report has one line for each file and one for all") {
    MeasuredRun run = makeGateRun(45, 58); // all new prompts fail on the first try, two also after the repair
    run.result.tracks[3].model = "claude-sonnet-5-6";
    run.result.tracks[4].first = Check::none;
    const std::string report = describe(run);
    std::istringstream lines(report);
    std::string head, known, fresh, all;
    std::getline(lines, head);
    std::getline(lines, known);
    std::getline(lines, fresh);
    std::getline(lines, all);
    CHECK(contains(head, "First try"));
    CHECK(known.starts_with("known.tsv"));
    CHECK(contains(known, " 44 of 50 (88 %) "));
    CHECK(contains(known, " 49 of 50 (98 %) "));
    CHECK(contains(known, "10.0 s"));
    CHECK(known.ends_with("20.0 s"));
    CHECK(fresh.starts_with("new.tsv"));
    CHECK(contains(fresh, " 0 of 10 (0 %) "));
    CHECK(contains(fresh, " 8 of 10 (80 %) "));
    CHECK(all.starts_with("All"));
    CHECK(contains(all, " 44 of 60 (73 %) "));
    CHECK(contains(report, "gave no part: 1."));
    CHECK(contains(report, "different model than the selected one: 1."));
}

TEST_CASE("The report has the silent knobs of each knob page (F7)") {
    MeasuredRun run = makeGateRun(45, 58);
    run.result.tracks[3].firstSilentKnobs = {1, 0, 2, 0};
    run.result.tracks[7].firstSilentKnobs = {0, 0, 1, 4};
    run.result.tracks[7].lastSilentKnobs = {0, 1, 0, 0};
    const std::string report = describe(run);
    CHECK(contains(report, "\nSilent knobs          Texture   Shape     Effects   Filter\n"
                           "First try             1         0         3         4\n"
                           "At the end            0         1         0         0\n"));
}

TEST_CASE("The test of the output folder leaves nothing in it") {
    const auto folder =
        std::filesystem::temp_directory_path() / ("octet-output-" + std::to_string(::getpid()));
    std::filesystem::remove_all(folder);
    checkOutputFolder(folder);
    CHECK(std::filesystem::is_empty(folder));
    checkOutputFolder(folder); // for example after the user stopped the program at the key

    saveText(folder / kResultsFile, resultsTable({}));
    CHECK_THROWS_AS(checkOutputFolder(folder), std::runtime_error);
    std::filesystem::remove(folder / kResultsFile);

    using std::filesystem::perms;
    const perms notWritable = GENERATE(perms::owner_read, perms::owner_read | perms::owner_exec);
    std::filesystem::permissions(folder, notWritable);
    CHECK_THROWS_WITH(checkOutputFolder(folder), Catch::Matchers::ContainsSubstring("Cannot write"));
    std::filesystem::permissions(folder, std::filesystem::perms::owner_all);
    std::filesystem::remove_all(folder);
}

TEST_CASE("The files have the part, the raw answers and one line for each track") {
    const auto folder =
        std::filesystem::temp_directory_path() / ("octet-measurement-" + std::to_string(::getpid()));
    std::filesystem::remove_all(folder);
    MeasuredTrack track;
    track.row = makeRows(1).front();
    track.first = Check::fail;
    track.firstProblem = "line one\n\tline two";
    track.part = "{}";
    track.answers = {"names", "first", ""};
    saveTrack(folder, track);
    CHECK(readFile(folder / "01.json") == "{}\n");
    CHECK(readFile(folder / "raw" / "01-0.json") == "names\n");
    CHECK(readFile(folder / "raw" / "01-1.json") == "first\n");
    CHECK_FALSE(std::filesystem::exists(folder / "raw" / "01-2.json"));
    std::filesystem::remove_all(folder);

    std::istringstream table(resultsTable({track}));
    std::string head;
    std::string line;
    std::getline(table, head);
    std::getline(table, line);
    CHECK(std::count(head.begin(), head.end(), '\t') == std::count(line.begin(), line.end(), '\t'));
    CHECK(contains(line, "01\tknown.tsv\tchords\tfail\t-\tno\t-\t"));
}

TEST_CASE("The prompts of the quality test are usable, and a wrong line is named") {
    const auto rows = readPrompts(readFile(OCTET_SOURCE_DIR "/quality/prompts.tsv"));
    REQUIRE(rows.size() == 50);
    CHECK(rows[31].number == "32");
    CHECK(rows[31].scale == Scale{0, ScaleType::blues});
    CHECK(rows[0].tempo == 124.0);

    const std::string good = "1\tbass\t120\tC\tminor\tsub bass\r\n";
    CHECK(readPrompts(good).front().prompt == "sub bass");
    for (const std::string bad :
         {"2\tbass\t120\tC\tminor", "../2\tbass\t120\tC\tminor\tx", "2\tbass\t200\tC\tminor\tx",
          "2\tbass\t120\tH\tminor\tx", "2\tbass\t120\tC\tmonir\tx", "2\tbass\t120\tC\tminor\t ",
          "1\tbass\t120\tC\tminor\tx"}) {
        CAPTURE(bad);
        std::string message;
        try {
            readPrompts(good + bad);
        } catch (const std::runtime_error& e) {
            message = e.what();
        }
        CHECK(contains(message, "Line 2 "));
    }
}

TEST_CASE("The prompts of the gate are usable together with the known prompts") {
    const std::filesystem::path folder = OCTET_SOURCE_DIR "/quality";
    const auto rows = readPromptFiles({folder / "prompts.tsv", folder / "prompts-gate.tsv"});
    REQUIRE(rows.size() == static_cast<std::size_t>(kGatePrompts));
    CHECK(rows[0].file == "prompts.tsv");
    CHECK(rows[50].file == "prompts-gate.tsv");
    CHECK(rows[50].number == "51");
    for (const PromptRow& row : rows)
        CHECK(row.prompt.size() < 400); // the limit of the prompt field

    CHECK(contains(problemOf({folder / "prompts.tsv", folder / "prompts.tsv"}), "The number 01 is in"));
    CHECK(contains(problemOf({folder / "missing.tsv"}), "Cannot read"));
}

// --- a run with an audio clip (F5) ---

namespace {

std::string number(std::uint32_t value, int count) {
    std::string bytes;
    for (int i = 0; i < count; ++i)
        bytes += static_cast<char>(value >> (8 * i) & 0xffu);
    return bytes;
}

struct WavFormat {
    std::uint32_t code = 1;
    std::uint32_t channels = 1;
    std::uint32_t rate = 44100;
    std::uint32_t bits = 16;
};

std::string wavFile(const WavFormat& format, const std::string& data) {
    const std::uint32_t frame = format.channels * format.bits / 8;
    return "RIFF" + number(static_cast<std::uint32_t>(data.size()) + 48, 4) + "WAVE" + "odd " + number(3, 4) +
           std::string(4, 'x') + "fmt " + number(16, 4) + number(format.code, 2) +
           number(format.channels, 2) + number(format.rate, 4) + number(format.rate * frame, 4) +
           number(frame, 2) + number(format.bits, 2) +
           "data" + number(static_cast<std::uint32_t>(data.size()), 4) + data;
}

/// A sine with 441 Hz and the level 0.5.
std::string sineData(const WavFormat& format, double seconds) {
    std::string data;
    for (int i = 0; i < static_cast<int>(seconds * 44100.0); ++i) {
        const double value = 0.5 * std::sin(2.0 * 3.14159265358979 * i / 100.0);
        const auto integer =
            static_cast<std::int32_t>(std::ldexp(value, static_cast<int>(format.bits) - 1));
        const auto bits = format.code == 3 ? std::bit_cast<std::uint32_t>(static_cast<float>(value))
                                           : static_cast<std::uint32_t>(integer);
        for (std::uint32_t channel = 0; channel < format.channels; ++channel)
            data += number(bits, static_cast<int>(format.bits) / 8);
    }
    return data;
}

/// A file that goes away at the end.
class ClipPath {
public:
    explicit ClipPath(const std::string& content)
        : path_(std::filesystem::temp_directory_path() /
                ("octet-clip-" + std::to_string(::getpid()) + ".wav")) {
        std::ofstream(path_, std::ios::binary) << content;
    }
    ClipPath(const ClipPath&) = delete;
    ClipPath& operator=(const ClipPath&) = delete;
    ~ClipPath() { std::filesystem::remove(path_); }
    const std::filesystem::path& get() const { return path_; }

private:
    const std::filesystem::path path_;
};

std::string clipProblem(const std::string& content) {
    const ClipPath file(content);
    try {
        readClipFile(file.get());
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

} // namespace

TEST_CASE("The clip of a measurement can have each format of GrooveLM (F5)") {
    const WavFormat format = GENERATE(WavFormat{1, 1}, WavFormat{1, 2}, WavFormat{1, 2, 44100, 24},
                                      WavFormat{3, 1, 44100, 32}, WavFormat{3, 2, 44100, 32});
    CAPTURE(format.code, format.channels, format.bits);
    const ClipPath file(wavFile(format, sineData(format, 1.0)));
    const AudioResult result = readClipFile(file.get());
    REQUIRE(result.clip != nullptr);
    CHECK(result.clip->wav.size() == 44 + 2 * 44100);
    CHECK(result.values.length == 1.0);
    CHECK(std::abs(result.values.peak + 6.02) < 0.05);
    CHECK(result.source.path.empty()); // so a report cannot have it
    CHECK(result.source.name.empty());
}

TEST_CASE("The measurement reads the file of the offline renderer (F5)") {
    const ClipPath file("");
    {
        WavFile output(file.get(), 44100.0);
        std::vector<float> samples(44100);
        for (std::size_t i = 0; i < samples.size(); ++i)
            samples[i] = i % 100 < 50 ? 0.25f : -0.25f;
        output.write(samples.data(), samples.data(), 44100);
        CHECK(output.finish());
    }
    CHECK(readClipFile(file.get()).values.length == 1.0);
}

TEST_CASE("A clip has 30 seconds at most (F5)") {
    const WavFormat format;
    const ClipPath file(wavFile(format, sineData(format, 31.0)));
    CHECK(readClipFile(file.get()).values.length == 30.0);
}

TEST_CASE("The measurement refuses a clip that it cannot use (F5)") {
    using Catch::Matchers::ContainsSubstring;
    const WavFormat format;
    const std::string good = wavFile(format, sineData(format, 0.3));
    CHECK(clipProblem(good).empty());
    CHECK(clipProblem(good.substr(0, 20'000)).empty()); // the file is cut, but 0.2 seconds are there
    for (const std::size_t size : {0u, 3u, 11u, 12u, 19u, 27u, 40u, 47u})
        CHECK_THAT(clipProblem(good.substr(0, size)), ContainsSubstring("not a WAV file"));
    CHECK_THAT(clipProblem(good.substr(0, 60)), ContainsSubstring("too short"));
    CHECK_THAT(clipProblem(wavFile(format, sineData(format, 0.1))), ContainsSubstring("too short"));
    CHECK_THAT(clipProblem(wavFile(format, std::string(50'000, '\0'))), ContainsSubstring("silent"));
    CHECK_THAT(clipProblem(wavFile({1, 1, 48000}, sineData(format, 0.3))), ContainsSubstring("--rate 44100"));
    CHECK_THAT(clipProblem(wavFile({1, 3}, sineData(format, 0.3))), ContainsSubstring("one or two channels"));
    CHECK_THAT(clipProblem(wavFile({1, 0}, sineData(format, 0.3))), ContainsSubstring("one or two channels"));
    CHECK_THAT(clipProblem(wavFile({7, 1, 44100, 8}, sineData(format, 0.3))),
               ContainsSubstring("16 or 24 bits"));
    CHECK_THROWS_WITH(readClipFile("/none/clip.wav"), ContainsSubstring("Cannot read the clip"));
}

TEST_CASE("The measurement gives the clip to the model as the app does (F5)") {
    const WavFormat format;
    const ClipPath file(wavFile(format, sineData(format, 1.0)));
    const bool sendsAudio = GENERATE(true, false);
    const AudioMode mode = GENERATE(AudioMode::match, AudioMode::imitate);
    SilentKnobRig rig;
    if (sendsAudio)
        rig.provider->answerWithAudio(SilentKnobRig::part("Broken"));
    else
        rig.answerPart("Broken");
    rig.answerPart("Good");

    MeasureOptions options{"fake-model", 1, nullptr};
    options.audio = std::make_shared<const AudioResult>(readClipFile(file.get()));
    options.audioMode = mode;
    options.sendsAudio = sendsAudio;
    const auto result =
        measureProvider(*rig.backends, rig.provider, makeRows(1), options, [](const auto&) {});
    REQUIRE(result.tracks.size() == 1);
    const MeasuredTrack& track = result.tracks.front();
    CHECK(track.repair == Check::pass);
    CHECK(track.usedAudio == sendsAudio);

    const auto requests = rig.provider->requests();
    REQUIRE(requests.size() == 3);
    CHECK_FALSE(contains(requests[0].prompt, "THE AUDIO CLIP"));
    CHECK(contains(requests[1].prompt, "THE AUDIO CLIP"));
    CHECK(contains(requests[1].prompt, "Come as near to the clip") == (mode == AudioMode::imitate));
    CHECK(requests[0].clip == nullptr);
    CHECK(requests[1].clip == (sendsAudio ? options.audio->clip : nullptr));
    CHECK(requests[2].clip == nullptr);

    MeasuredRun run{"fake", "fake-model", makeRows(1), result, true};
    const std::string heard = sendsAudio ? "1 of 1." : "0 of 1.";
    CHECK(contains(describe(run), "got the clip as audio: " + heard));
    CHECK(contains(resultsTable(result.tracks), sendsAudio ? "\tyes\tLine 3" : "\tno\tLine 3"));
}

TEST_CASE("A run with an audio clip is never the gate (F5)") {
    MeasuredRun run = makeGateRun(60, 60);
    CHECK(passesGate(run));
    CHECK_FALSE(contains(describe(run), "clip"));
    run.hasAudio = true;
    CHECK_FALSE(passesGate(run));
    CHECK(gateProblem(run) == "The gate has no audio clip.");
}
