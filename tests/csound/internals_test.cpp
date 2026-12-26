// Tests of conditions that the public interface cannot produce reliably. Only this file uses private headers.
#include "../../backends/csound/src/Arena.h"
#include "../../backends/csound/src/CsoundInstrument.h"
#include "../../backends/csound/src/LargeStack.h"
#include "../../backends/csound/src/Tokenizer.h"
#include "KnobPageParts.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace octet;
using namespace octet::test;
using octet::csound::Arena;
using octet::csound::CsoundInstrument;

namespace {

std::string withoutComments(const std::string& voice) {
    return codeSection(backend().withoutComments({{"voice", voice}}), "voice");
}

/// The kind and the text of each token.
std::vector<std::pair<int, std::string>> tokensOf(const std::string& code) {
    std::vector<std::pair<int, std::string>> list;
    for (const csound::Token& token : csound::tokenize(code))
        list.emplace_back(static_cast<int>(token.kind), token.text);
    return list;
}

} // namespace

TEST_CASE("The arena opens its reserve only on request", "[csound][internals]") {
    Arena arena(4096, 4096);
    REQUIRE(arena.valid());
    CHECK(arena.allocate(5000) == nullptr);
    while (arena.allocate(64) != nullptr) {
    }
    CHECK(arena.used() == 4096);
    arena.openReserve();
    void* memory = arena.allocate(64);
    REQUIRE(memory != nullptr);
    CHECK(arena.owns(memory));
    while (arena.allocate(64) != nullptr) {
    }
    CHECK(arena.used() == 8192);
}

TEST_CASE("An instrument with a full arena unloads", "[csound][internals]") {
    // Csound takes new memory when it frees an instance. Without the reserve this stopped the process.
    const Part part = makeTestPart("aL = 0.1\naR = 0.1", "a1 delay aL, 0.1");
    const auto large = CsoundInstrument::create(part, 120.0, 48000.0);
    REQUIRE(large.instrument);
    const std::size_t used = large.instrument->memoryUsed();
    for (const std::size_t free : {0, 64, 128, 256, 1024, 1344, 2048, 65536}) {
        INFO(free << " free bytes");
        auto full = CsoundInstrument::create(part, 120.0, 48000.0, used + free);
        INFO(full.error);
        REQUIRE(full.instrument);
        CHECK(full.instrument->memoryUsed() == used);
        full.instrument.reset();
    }
    CHECK(CsoundInstrument::create(part, 120.0, 48000.0, used - 4096).instrument == nullptr);
}

TEST_CASE("The load makes the voices that the user can need after an edit", "[csound][internals]") { // H7, F6
    // A note that needs a new voice takes memory from the arena.
    const auto hasVoices = [](const Part& part, int count) {
        const auto loaded = CsoundInstrument::create(part, 120.0, 48000.0);
        REQUIRE(loaded.instrument);
        const std::size_t used = loaded.instrument->memoryUsed();
        const std::vector<NoteEvent> notes(static_cast<std::size_t>(count), {0, 60, 0.7F, 1.0});
        render(*loaded.instrument, notes, 1024, {512}, startValues(part));
        return loaded.instrument->memoryUsed() == used;
    };
    Part part = makeTestPart("aL oscili 0.01, iFreq\naR = aL");
    part.notes.clear();
    CHECK(hasVoices(part, 16));
    CHECK_FALSE(hasVoices(part, 17)); // so this test can see a missing voice

    // The notes of a track of 4 steps sound together with the releases of the next passes.
    part.steps = 4;
    for (int i = 0; i < 10; ++i)
        part.notes.push_back({0.0, 1.0, 60 + i, 0.8});
    CHECK(hasVoices(part, 50));
    part.mutedSteps = {0}; // the user can switch it on
    CHECK(hasVoices(part, 50));
}

TEST_CASE("The estimate of the voices does not decide if a part loads", "[csound][internals]") { // H7, F6
    // A voice needs about 1.2 MB, so 64 voices are larger than the memory. Only some voices sound.
    Part part = makeTestPart("aenv linsegr 0, 0.002, 1, 0.1, 0\na1 oscili 0.2, iFreq\n"
                             "a2 vdelay3 a1, a(200), 1500\na3 vdelay3 a1, a(300), 1500\n"
                             "aL = (a1 + a2) * aenv\naR = (a1 + a3) * aenv");
    StepSettings roll;
    roll.step = 8;
    roll.retrig = Retrig{RetrigRate::r64, 4, 0.0};
    part.stepSettings = {roll};
    const auto [instrument, error] = CsoundInstrument::create(part, 120.0, 48000.0);
    INFO(error);
    REQUIRE(instrument);
    const std::size_t limit = CsoundInstrument::memoryLimit(48000.0);
    CHECK(instrument->memoryUsed() > limit / 2);
    CHECK(instrument->memoryUsed() < limit / 4 * 3 + (std::size_t{2} << 20));
    // The rest is for more voices.
    const std::vector<NoteEvent> notes(45, NoteEvent{0, 60, 0.7F, 0.5});
    render(*instrument, notes, 4096, {512}, startValues(part));
    CHECK_FALSE(instrument->failed());

    // A part that cannot have 16 voices still does not load.
    part.code[0].text += "\na4 delay a1, 4\naL = aL + a4\na5 vdelay3 a1, a(300), 6000\naR = aR + a5\n";
    const auto large = CsoundInstrument::create(part, 120.0, 48000.0);
    CHECK_FALSE(large.instrument);
}

TEST_CASE("The memory limit grows with the sample rate", "[csound][internals]") {
    CHECK(CsoundInstrument::memoryLimit(44100.0) == std::size_t{64} << 20);
    CHECK(CsoundInstrument::memoryLimit(48000.0) == std::size_t{64} << 20);
    CHECK(CsoundInstrument::memoryLimit(192000.0) == std::size_t{256} << 20);
    // The example with the largest need plays all its voices at each rate.
    const Part& part = example("Grain cloud");
    for (const double sampleRate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const auto instrument = load(part, sampleRate);
        INFO(sampleRate);
        REQUIRE(instrument);
        render(*instrument, std::vector<NoteEvent>(64, NoteEvent{0, 60, 0.7F, 10.0}), 2048, {512},
               startValues(part));
        CHECK_FALSE(instrument->failed());
    }
}

namespace {

/// Uses more than 1 KB of the stack for each level. The sum of the addresses keeps each level on the stack.
int useStack(int levels) { // NOLINT(misc-no-recursion)
    std::array<volatile char, 1024> space{};
    space[static_cast<std::size_t>(levels) % space.size()] = 1;
    int (*volatile next)(int) = &useStack;
    const int below = levels == 0 ? 0 : next(levels - 1);
    return below + space[static_cast<std::size_t>(levels) % space.size()];
}

} // namespace

TEST_CASE("The large stack is larger than the stack of a thread", "[csound][internals]") {
    int levels = 0;
    std::thread([&] { csound::runOnLargeStack([&] { levels = useStack(4000); }); }).join();
    CHECK(levels == 4001);
    CHECK_THROWS_AS(csound::runOnLargeStack([] { throw std::runtime_error("test"); }), std::runtime_error);
}

TEST_CASE("The comments of the code go away, and the rest stays (F4, G2)", "[csound][internals]") {
    CHECK(withoutComments("a1 = 1 ; like Somebody\na2 = 2") == "a1 = 1 \na2 = 2");
    CHECK(withoutComments("a1 = 1 // like Somebody\r\na2 = 2") == "a1 = 1 \r\na2 = 2");
    CHECK(withoutComments("a1 = 1 /* like\nSomebody\n*/ + 2") == "a1 = 1   + 2");
    CHECK(withoutComments("a1/**/a2") == "a1 a2");
    CHECK(withoutComments("a1 = 1 /* like\nSomebody") == "a1 = 1  ");
    CHECK(withoutComments("a1 = 1 /*/ Somebody") == "a1 = 1  ");
    CHECK(withoutComments("a1 = 4 / 2 * 3") == "a1 = 4 / 2 * 3");
    CHECK(withoutComments("; /* Somebody\na1 = 1") == "\na1 = 1");
    CHECK(withoutComments("/* ; */ a1 = 1") == "  a1 = 1");
    CHECK(withoutComments("a1 = \\ ; Somebody\n 2") == "a1 = \\ \n 2");
    CHECK(withoutComments("").empty());
    CHECK(withoutComments(";").empty());
    for (const char* code : {"a1 = 1 ; x\na2 = 2 /* y\nz */ + 3 // w\na3 = 3", "a1 = \\ ; x\n 2\na2 = 3"})
        CHECK(tokensOf(withoutComments(code)) == tokensOf(code));
}

TEST_CASE("The examples load without their comments (F4)", "[csound][internals]") {
    for (const TrackVersion& version : backend().examples()) {
        INFO(version.part.title);
        Part part = version.part;
        part.code = backend().withoutComments(part.code);
        for (const CodeSection& section : part.code) {
            CHECK(section.text.find(';') == std::string::npos);
            CHECK(tokensOf(section.text) == tokensOf(codeSection(version.part.code, section.name)));
        }
        const LoadResult result = backend().load(part, 120.0, {48000.0, 512});
        CHECK(result.error.empty());
        CHECK(result.instrument);
    }
}

TEST_CASE("The code for Csound of an old sound stays the same", "[csound][internals]") { // F7
    const csound::Orchestra old = csound::makeOrchestra(makeTestPart("aL = kK1\naR = iK4", "aL = aL * kK2"));
    REQUIRE(old.error.empty());
    CHECK(old.text == R"(maxalloc 1, 64, 1
instr 1
octstart
iNote = p4
iVel = p5
iDur = p3
iFreq = cpsmidinn(iNote)
iK1, iK2, iK3, iK4, iBeat octknobsi
kK1, kK2, kK3, kK4, kBeat octknobsk
aL = 0
aR = 0
aL = kK1
aR = iK4
octvoice aL, aR
endin
instr 2
octstart
iK1, iK2, iK3, iK4, iBeat octknobsi
kK1, kK2, kK3, kK4, kBeat octknobsk
aL, aR octbus
aL = aL * kK2
octoutput aL, aR
endin
instr 3
turnoff2_i 1, 0, 1
endin
instr 4
turnoff2_i 1, 0, 0
turnoff2_i 2, 0, 0
endin
instr 5
seed 20011
endin
)");

    const csound::Orchestra current =
        csound::makeOrchestra(makeTestPart16("aL = kK1\naR = iK4", "aL = aL * kK2"));
    REQUIRE(current.error.empty());
    CHECK(current.text.find("iK14, iK15, iK16, iBeat octknobsi16\n") != std::string::npos);
    CHECK(current.text.find("kK14, kK15, kK16, kBeat octknobsk16\n") != std::string::npos);
    CHECK(current.voiceLine == old.voiceLine); // so an error has the correct line
    CHECK(current.fxLine == old.fxLine);
}
