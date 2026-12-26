// Attacks on the guard through the public interface. Each attack must stop before Csound sees the code.
#include "CsoundTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <thread>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::ContainsSubstring;

namespace {

std::string voiceError(const std::string& code) {
    return backend().load(makeTestPart(code), 120.0, {}).error;
}
std::string fxError(const std::string& code) {
    return backend().load(makeTestPart("aL = 0", code), 120.0, {}).error;
}

struct Attack {
    std::string code;
    std::string named; // the text that the message must contain
};

void requireRejected(const std::vector<Attack>& attacks) {
    for (const Attack& attack : attacks) {
        const std::string voice = voiceError(attack.code);
        INFO(attack.code << "\n-> " << voice);
        CHECK_THAT(voice, ContainsSubstring("voice line "));
        CHECK_THAT(voice, ContainsSubstring(attack.named));
        CHECK_THAT(fxError(attack.code), ContainsSubstring("fx line "));
    }
}

void requireAccepted(const std::vector<std::string>& codes) {
    for (const std::string& code : codes) {
        INFO(code);
        CHECK(voiceError(code).empty());
    }
}

} // namespace

TEST_CASE("The guard rejects opcodes for files, processes, network and output", "[csound][guard]") {
    requireRejected({
        {"a1 diskin2 \"/etc/passwd\", 1", "files"},
        {"a1 diskin 1, 1", "diskin"},
        {"a1 soundin 1", "soundin"},
        {"a1 loscil 1, 440, 1", "loscil"},
        {"fout \"x.wav\", 4, a1", "files"},
        {"a1 diskin2 1, 1", "diskin2"},
        {"fout 1, 4, a1", "fout"},
        {"i1 fiopen 1, 2", "fiopen"},
        {"i1 system_i 1, 2", "system_i"},
        {"i1 = system_i(1, 2)", "system_i"},
        {"pyinit", "pyinit"},
        {"pyruni 1", "pyruni"},
        {"i1 getcfg 1", "getcfg"},
        {"out aL, aR", "'out'"},
        {"outs aL, aR", "aL and aR"},
        {"outch 1, aL", "'outch'"},
        {"chnset 1, 2", "chnset"},
        {"k1 chnget 1", "chnget"},
        {"zawm aL, 1", "zawm"},
        {"a1 inch 1", "inch"},
        {"a1 in", "'in'"},
        {"print iK1", "print"},
        {"printks 1, 2", "printks"},
        {"OSCsend 1, 2", "OSCsend"},
        {"k1 OSClisten 1, 2", "OSClisten"},
        {"sockrecv 1", "sockrecv"},
        {"socksend a1, 1, 2, 3", "socksend"},
        {"k1 midiin", "midiin"},
        {"noteon 1, 2, 3", "noteon"},
        {"i1 ftload 1, 2", "ftload"},
        {"ftsave 1, 2, 3", "ftsave"},
        {"tablew 1, 2, 3", "tablew"},
        {"tabw 1, 2, 3", "tabw"},
        {"i1 ftgen 1, 0, 16, 1, 0", "ftgen"},
        {"exitnow", "exitnow"},
        {"seed 0", "seed"},
        {"a1 STKClarinet 440, 1", "STKClarinet"},
        {"a1 hrtfmove2 a2, 1, 1, 1, 1", "hrtfmove2"},
    });
}

TEST_CASE("The guard rejects events, instruments and other tracks", "[csound][guard]") {
    requireRejected({
        {"event 1, 1, 0, 1", "event"},
        {"event_i 1, 1, 0, 1", "event_i"},
        {"schedule 1, 0, 1", "schedule"},
        {"schedkwhen 1, 0, 1, 1, 0, 1", "schedkwhen"},
        {"scoreline_i 1", "scoreline_i"},
        {"turnoff", "turnoff"},
        {"turnoff2 1, 0, 0", "turnoff2"},
        {"i1 compileorc 1", "compileorc"},
        {"i1 compilestr 1", "compilestr"},
        {"i1 evalstr 1", "evalstr"},
        {"readscore 1", "readscore"},
        {"massign 1, 2", "massign"},
        {"maxalloc 1, 1000", "maxalloc"},
        {"xtratim 1000", "xtratim"},
        {"alwayson 1", "alwayson"},
        {"subinstr 1", "subinstr"},
        {"endin", "'endin'"},
        {"aL = 0\nendin\ninstr 99\naL = 0", "line 2"},
        {"instr 5", "'instr'"},
        {"opcode evil, 0, 0", "'opcode'"},
        {"endop", "'endop'"},
        {"xout a1", "'xout'"},
        {"i1 xin", "'xin'"},
        {"struct Evil a:i", "'struct'"},
        {"declare evil(a):(b)", "'declare'"},
        // Opcodes of the host are not for generated code.
        {"octbus", "octbus"},
        {"octoutput aL, aR", "octoutput"},
        {"i1 = octlimit(1, 2, 3)", "octlimit"},
        {"k1 = octdensity(1, 2, 3)", "octdensity"},
    });
}

TEST_CASE("The guard rejects loops, jumps and init passes", "[csound][guard]") {
    requireRejected({
        {"while 1 == 1 do\naL = 0\nod", "'while'"},
        {"until 1 == 0 do\nod", "'until'"},
        {"for k1 in 1 do\nod", "'for'"},
        {"goto here", "'goto'"},
        {"kgoto here", "'kgoto'"},
        {"igoto here", "'igoto'"},
        {"if iNote > 3 goto here", "'goto'"},
        {"if iNote > 3 igoto here", "'igoto'"},
        {"if (iNote > 3) kgoto here", "'kgoto'"},
        {"loop_lt i1, 1, 10, here", "loop_lt"},
        {"timout 0, 1, here", "timout"},
        {"reinit here", "reinit"},
        {"here:\naL = 0", "here"},
        {"ahere:\naL = 0", "labels"},
        {"switch iNote\nendsw", "'switch'"},
        {"tigoto here", "tigoto"},
        {"cggoto 1 == 1, here", "cggoto"},
    });
}

TEST_CASE("The guard rejects strings, macros, arrays and foreign variables", "[csound][guard]") {
    requireRejected({
        {"a1 = \"text\"", "strings"},
        {"a1 = {{ text }}", "strings"},
        {"Sname = 1", "Sname"},
        {"Sname strcpy 1", "Sname"},
        {"#include \"/etc/passwd\"", "#"},
        {"#define X #out aL#\n$X", "#"},
        {"# include 1", "#"},
        {"$X", "$"},
        {"a1 = $M_PI", "$"},
        {"#ifdef X\n#endif", "#"},
        {"gaevil = aL", "gaevil"},
        {"gi1 = 1", "gi1"},
        {"gk1 = 1", "gk1"},
        {"aL = ga1", "ga1"},
        {"aL = gSname", "gSname"},
        {"evil@global:a = aL", "@"},
        {"evil:a = aL", "evil"},
        {"aevil:a = aL", "aevil"},
        {"a1[] init 4", "arrays"},
        {"k1[0] = 1", "arrays"},
        {"a1 = a2[0]", "arrays"},
        {"a1 = lin.field", "lin"},
        {"a1 = aL.field", "."},
        {"fsig pvsanal aL, 1024, 256, 1024, 1", "fsig"},
        {"wsig = 1", "wsig"},
        {"p4 = 3", "p4"},
        {"aL = p99", "p99"},
        {"sr = 1", "sr"},
        {"ksmps = 1", "ksmps"},
        {"0dbfs = 1", "'1'"},
        {"aL = -> a2", ">"},
        {"aL = a1 | a2", "|"},
        {"aL = ~a1", "~"},
        {"aL = a1 << 2", "<"},
        {"aL = `ls`", "`"},
    });
}

TEST_CASE("Comments, case, line joins and foreign characters do not hide code", "[csound][guard]") {
    requireRejected({
        {"/* comment */ outs aL, aR", "outs"},
        {"/* a */out/* b */s aL, aR", "'out'"},
        {"aL = 0 ; comment\nouts aL, aR", "line 2"},
        {"aL = 0 // comment\r\nouts aL, aR", "line 2"},
        {"aL = 0 // comment\routs aL, aR", "line 2"},
        {"/* two\nlines */\nouts aL, aR", "line 3"},
        {"/* no end\nouts aL, aR", "no end"},
        {"/* a /* b */ outs aL, aR */", "outs"},
        {"aL = \\\nouts(1, 2)", "outs"},
        {"o\\\nuts aL, aR", "'o'"},
        {"sys\\\ntem_i 1, 2", "'sys'"},
        {"; comment \\\nouts aL, aR", "line 2"},
        {"// comment \\\nouts aL, aR", "line 2"},
        {"aL = (1 +\nouts(1))", "outs"},
        {"aL = 1,\nouts(1)", "','"},
        {"OUTS aL, aR", "OUTS"},
        {"Outs aL, aR", "Outs"},
        {"\xd0\xbeuts aL, aR", "ASCII"}, // a Cyrillic letter that looks like o
        {"aL\xc2\xa0= 0", "ASCII"},      // a space that is not ASCII
        {"\xef\xbb\xbf"
         "aL = 0",
         "ASCII"},                                  // a byte order mark
        {"aL = 0\xe2\x80\xa8outs aL, aR", "ASCII"}, // a Unicode line separator
        {std::string("aL = 0\0outs aL, aR", 18), "ASCII"},
        {"aL = 0\x0bouts aL, aR", "ASCII"},
        {"aL = 0\x1b[2J", "ASCII"},
        {"aL = tab:a(1, 2)", "tab"},
        {"aL = diskin2:a(1)", "diskin2"},
        {"aL = iNote == 1 ? outs(1, 2) : 0", "outs"},
        {"aL = iNote == 1 ? 0 : system_i(1, 2)", "system_i"},
        {"if system_i(1, 2) == 0 then\nendif", "system_i"},
        {"aL oscili system_i(1, 2), 440", "system_i"},
        {"aL = oscili(0.1, 440); outs aL, aR\nouts aL, aR", "line 2"},
    });
}

TEST_CASE("The guard rejects broken structure", "[csound][guard]") {
    requireRejected({
        {"aL = ", "end of the line"},
        {"aL = (1 + 2", "')'"},
        {"aL = 1 + 2)", "'('"},
        {"aL = 1 2", "one statement"},
        {"aL = 0 aR = 0", "one statement"},
        {"if iNote == 3 then\naL = 0", "endif"},
        {"endif", "'if'"},
        {"else", "'if'"},
        {"if iNote == 3 then\nelse\nelse\nendif", "else"},
        {"if iNote = 3 then\nendif", "'then'"},
        {"if iNote == 3\nendif", "'then'"},
        {"a1, a2 = 1", "one value"},
        {"aL = 1e999", "number"},
        {"aL = 0x41", "number"},
        {"aL = 1.2.3", "number"},
        {"aL = " + std::string(100, '1'), "digits"},
        {"aL = " + std::string(60, '(') + "1" + std::string(60, ')'), "parentheses"},
        {"aL = " + std::string(500, '-') + "1", "complex"},
        {"a" + std::string(200, 'x') + " = 1", "long"},
    });
    std::string many;
    for (int i = 0; i < 2000; ++i)
        many += "aL = 0\n";
    CHECK_THAT(voiceError(many), ContainsSubstring("too many statements"));
    CHECK_THAT(voiceError(std::string(100000, ' ')), ContainsSubstring("too long"));
}

TEST_CASE("The guard limits the length of a statement", "[csound][guard]") {
    // Csound calls itself for each operator. A chain of 1400 operators was too much for the stack of a
    // thread.
    const auto chain = [](const std::string& start, const std::string& link, int count) {
        std::string code = start;
        for (int i = 0; i < count; ++i)
            code += link;
        return code;
    };
    const std::string nested = "(kK1" + chain("", " + 1", 40) + ")";
    requireRejected({
        {chain("aL = 1", "+1", 3900), "too long"},
        {chain("aL = 1", "+1", 201), "too long"},
        {chain("kx = kK1", "*kK1", 1500), "too long"},
        {chain("aL = " + nested, " * " + nested, 5), "too long"},
        {chain("if kK1 > 0", " && kK1 > 0", 150) + " then\nendif", "too long"},
        {chain("aL oscili 0.1", " + 0.1", 150) + chain(", 440", " + kK1", 60), "too long"},
        {chain("kx = max(kK1", ", abs(kK1)", 120) + chain(")", " + 1", 90), "too long"},
    });
    // The longest statement loads also on a thread with a small stack, and each statement has its own count.
    std::string error = "no result";
    std::thread([&] {
        error = voiceError(chain("aL = 1", "+kK1", 200) + "\n" + chain("aR = 1", "*kK1", 200) + "\nif " +
                           chain("kK1 > 0", " && kK1 > 0", 99) + " then\naL = 0\nendif");
    }).join();
    CHECK(error == "");
}

TEST_CASE("The guard limits the sum of the delay times", "[csound][guard]") {
    const auto lines = [](const std::string& line, int count) {
        std::string code;
        for (int i = 0; i < count; ++i)
            code += line + "\n";
        return code;
    };
    CHECK(fxError(lines("a1 delay aL, 10", 3)).empty());
    CHECK_THAT(fxError(lines("a1 delay aL, 10", 4)),
               ContainsSubstring("fx line 4: the delay lines are too long"));
    CHECK_THAT(fxError(lines("a1 delayr 6\ndelayw aL", 6)), ContainsSubstring("at most 30 seconds"));
    CHECK_THAT(fxError(lines("a1 vdelay3 aL, 10, 8000", 4)), ContainsSubstring("too long"));
    CHECK_THAT(fxError(lines("a1 comb aL, 1, 9", 4)), ContainsSubstring("too long"));
    CHECK_THAT(fxError(lines("aL = delay(aL, 9) + delay(aR, 9)", 2)), ContainsSubstring("fx line 2"));
    CHECK(voiceError(lines("a1 delay aL, 2", 2)).empty());
    CHECK_THAT(voiceError(lines("a1 delay aL, 2", 3)), ContainsSubstring("at most 4 seconds in the voice"));
    // These opcodes have no delay line with this length.
    CHECK(fxError(lines("a1 follow aL, 5", 10)).empty());
}

TEST_CASE("The guard permits a sound module only in its section", "[csound][guard]") { // F8
    const std::string space = "aL, aR fx_space aL, aR, 0.5, 0.8, 0.5";
    const auto lines = [&space](int count) {
        std::string code;
        for (int i = 0; i < count; ++i)
            code += space + "\n";
        return code;
    };
    CHECK(voiceError("aL syn_chord 0.5, iFreq, 5, 0.4, kK1\naR = aL").empty());
    CHECK(fxError(lines(3)).empty());
    CHECK_THAT(fxError("aL syn_chord 0.5, 220, 5, 0.4, 0.3"),
               ContainsSubstring("'syn_chord' works only in voice"));
    CHECK_THAT(voiceError(space), ContainsSubstring("'fx_space' works only in fx"));
    CHECK_THAT(fxError(lines(4)), ContainsSubstring("fx line 4: use at most 3 of these together: fx_space"));
    CHECK_THAT(voiceError("aL syn_chord 0.5, iFreq, 11, 0.4, 0.3"),
               ContainsSubstring("must be from 0 to 10"));
    CHECK_THAT(fxError("aL, aR syn_struck 0.5, 220, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5"),
               ContainsSubstring("'syn_struck' works only in voice"));
    CHECK(voiceError("aL, aR res_modal aL, iFreq, 0.5, 0.5, 0.5, 0.5").empty());
    CHECK(fxError("aL, aR res_modal aL, 220, 0.5, 0.5, 0.5, 0.5").empty());
    const std::string spectral = "aL, aR fx_spectral aL, aR, 0, 0, 0, 0.5, 0, 0\n";
    const std::string looper = "aL, aR fx_looper aL, aR, 0.5, 0.5, 0, 0, 0, 0, 0\n";
    CHECK(fxError(spectral + looper + space).empty());
    const std::string texture = "aL, aR fx_texture aL, aR, 4, 0.3, 0.5, 0.3, 0, 0, 0.4, 0\n"; // F10
    const std::string echo = "aL, aR fx_echo aL, aR, 0.75 * kBeat, 0.6, 0.4, 1\n";
    CHECK(fxError(spectral + texture + echo + lines(3)).empty());
    CHECK_THAT(fxError(spectral + looper + texture + echo),
               ContainsSubstring("fx line 4: use at most 3 of these together: fx_grains, fx_stretch"));
    CHECK_THAT(voiceError(texture), ContainsSubstring("'fx_texture' works only in fx"));
    CHECK_THAT(voiceError(echo), ContainsSubstring("'fx_echo' works only in fx"));
    CHECK_THAT(fxError("aL, aR syn_grains 0.5, 220, 4, 0.5, 0.3, 0.3, 3"),
               ContainsSubstring("'syn_grains' works only in voice"));
    CHECK_THAT(fxError("aL, aR fx_echo aL, aR, 4, 0.6, 0.4, 1"), ContainsSubstring("from 0.02 to 3.8"));
    const std::string drift = "aL, aR fx_drift aL, aR, 11, 0.35, 0.4\n";
    const std::string hall = "aL, aR fx_hall aL, aR, 4, 0.55\n";
    const std::string tape = "aL, aR fx_tape aL, aR, 0.4, 0.6, 0.6\n";
    const std::string drive = "aL, aR fx_drive aL, aR, 0.25\n";
    CHECK(fxError(drive + space + "\n" + drift + hall + tape).empty());
    CHECK_THAT(fxError(drift + hall + hall + space), ContainsSubstring("fx line 4: use at most 3 of these"));
    for (const std::string& effect : {drift, hall, tape, drive})
        CHECK_THAT(voiceError(effect), ContainsSubstring("works only in fx"));
    CHECK_THAT(fxError("aL, aR fx_drift aL, aR, 3, 0.5, 0.4"), ContainsSubstring("from 4 to 30"));
    CHECK_THAT(fxError("aL, aR fx_hall aL, aR, 21, 0.5"), ContainsSubstring("from 0.3 to 20"));
    const std::string plate = "aL, aR fx_plate aL, aR, 10, 1\n";
    CHECK(fxError(plate + hall + drift + tape).empty());
    CHECK_THAT(fxError(plate + plate), ContainsSubstring("fx line 2: use 'fx_plate' at most 1 time"));
    CHECK_THAT(fxError(hall + drift + space + "\n" + plate),
               ContainsSubstring("fx line 4: use at most 3 of these together: fx_space, fx_drift, fx_hall"));
    CHECK_THAT(voiceError(plate), ContainsSubstring("works only in fx"));
    CHECK_THAT(fxError("aL, aR fx_plate aL, aR, 31, 1"), ContainsSubstring("from 1 to 30"));
    const std::string fold = "aL, aR fx_fold aL, aR, 0.5, 0.6\n";
    const std::string ring = "aL, aR fx_ring aL, aR, 165, 0.55, 0.7\n";
    const std::string vocoder = "aL, aR fx_vocoder aL, aR, aR, aL, 0.5, 0.44, 0.8\n";
    const std::string shift = "aL, aR fx_shift aL, aR, 2, -2, 0.45\n";
    CHECK(fxError(fold + shift + echo + drift).empty());
    CHECK(fxError(ring + vocoder).empty());
    CHECK_THAT(fxError(fold + ring + shift), ContainsSubstring("fx line 3: use at most 2 of these"));
    CHECK_THAT(fxError(vocoder + vocoder + vocoder), ContainsSubstring("fx line 3: use at most 2 of these"));
    for (const std::string& effect : {fold, ring, vocoder, shift})
        CHECK_THAT(voiceError(effect), ContainsSubstring("works only in fx"));
    CHECK_THAT(fxError("aL, aR fx_ring aL, aR, 10, 0.5, 0.7"), ContainsSubstring("from 20 to 12000"));
    CHECK_THAT(fxError("aL, aR fx_shift aL, aR, 2, -3000, 0.4"), ContainsSubstring("from -2000 to 2000"));
}

TEST_CASE("The guard limits memory and tables", "[csound][guard]") {
    requireRejected({
        {"a1 delayr 100000\ndelayw aL", "delayr"},
        {"a1 delayr -1\ndelayw aL", "delayr"},
        {"a1 delayr iK1\ndelayw aL", "plain number"},
        {"a1 delay aL, 1000", "argument 2 of 'delay'"},
        {"a1 vdelay3 aL, 10, 1000000", "vdelay3"},
        {"a1 comb aL, 1, 5000", "comb"},
        {"a1 deltapi 0.1", "delayr"},
        {"a1 delayr 1", "delayw"},
        {"a1 delayr 1\na2 delayr 1\ndelayw a1\ndelayw a2", "delayw"},
        {"delayw aL", "delayr"},
        {"if iNote == 3 then\na1 delayr 1\nendif\na2 deltapi 0.1\ndelayw aL", "same block"},
        {"a1 delayr 1\na2 deltapi 2\ndelayw aL", "deltapi"},
        {"i1 ftgenonce 1, 0, 1024, 10, 1", "must be 0"},
        {"i1 ftgenonce 0, 0, 1073741824, 10, 1", "power of two"},
        {"i1 ftgenonce 0, 0, 0, 1, 1", "power of two"},
        {"i1 ftgenonce 0, 0, 1000, 10, 1", "power of two"},
        {"i1 ftgenonce 0, 0, 1024, 1, 1", "GEN 1"},
        {"i1 ftgenonce 0, 0, 1024, -1, 1", "GEN -1"},
        {"i1 ftgenonce 0, 0, 1024, 23, 1", "GEN 23"},
        {"i1 ftgenonce 0, 0, 1024, 49, 1", "GEN 49"},
        {"i1 ftgenonce 0, 0, 1024, 52, 1", "GEN 52"},
        {"i1 ftgenonce 0, 0, 1024, 10.5, 1", "GEN 10.5"},
        {"i1 ftgenonce 0, 0, 1024, 11, 1e300", "100000"},
        {"i1 ftgenonce 0, 0, 1024, iK1, 1", "plain numbers"},
        {"i1 ftgenonce 0, 0, 1024, \"file\", 1", "strings"},
    });
    CHECK_THAT(voiceError("a1 delayr 5\ndelayw aL"), ContainsSubstring("from 0.0005 to 2"));
    CHECK(fxError("a1 delayr 5\na2 deltapi 4.9\ndelayw aL").empty());
    CHECK_THAT(fxError("p3 = 1"), ContainsSubstring("p3"));
    CHECK_THAT(fxError("aL = p4"), ContainsSubstring("p4"));
}

TEST_CASE("The guard accepts normal instrument code in all permitted forms", "[csound][guard]") {
    requireAccepted({
        "",
        "; only a comment",
        "aL = 0 ; Grüsse \xf0\x9f\x8e\xb5\naR = 0 // “quotes” and #include \"x\" $X",
        "aL = 0 /* outs aL, aR\n endin */\naR = 0",
        "aL = 0\r\naR = 0\r\n",
        "p3 = 0.4\nkenv expseg 1, p3, 0.001\naL = oscili(kenv, iFreq)",
        "aL = oscili:a(0.1, 440)\nkx = oscili:k(1, 2)",
        "aL, aR = reverbsc(aL, aR, 0.5, 9000)",
        "aL, aR reverbsc(aL, aR, 0.5, 9000)",
        "aL oscili (0.1 + 0.1) * iVel, (iFreq)",
        "aL += 0.1\naL *= 2\naL -= 0.1\naL /= 3",
        "kx = (iNote > 60 && iVel < 0.5 || !(iNote == 3) ? 1 : 0)\naL = kx",
        "kx = iNote > 60 ? kK1:kK2\naL = kx",
        "aL = -2^2 + 3 % 2 - -1",
        "aL = oscili(0.1, 440,\n  -1)",
        "aL = 0.1 +\n  0.2",
        "aL = 0.1 \\\n  + 0.2",
        "if iNote == 36 then\naL = 0\nelseif (iNote == 38) then\naL = 1\nelse\naL = 2\nendif",
        "if iNote == 36 ithen\naL = 0\nfi",
        "aL = 0dbfs * 0.1 + sr / 48000 + kr / 1500 + ksmps",
        "kx = i(kK1) + int(iNote / 12)\naL = a(kx)",
        "i1 ftgenonce 0, 0, 1024, 10, 1, 0.5\naL oscili 0.1, 440, i1",
        "aL = poscil(0.1, 440, ftgenonce(0, 0, 1024, 10, 1))",
        "aL delayr 0.5\natap deltapi 0.1 + kK1 * 0.2\ndelayw atap * 0.5\naL = atap",
        "a1 init 0\nk1, k2 init 0, 1\naL = a1 + k1 + k2",
    });
}

TEST_CASE("Csound never opens a file for generated code", "[csound][guard]") {
    // The marker name appears in each code. If a rejected code runs, the file exists after the test.
    const auto marker = std::filesystem::temp_directory_path() / "octet-guard-marker.txt";
    std::filesystem::remove(marker);
    const std::string name = "\"" + marker.string() + "\"";
    for (const std::string& code :
         {"fout " + name + ", 2, aL", "i1 system_i 1, \"touch " + marker.string() + "\"",
          "dumpk kK1, " + name + ", 1, 1", "ftsave " + name + ", 1, 1"})
        CHECK_FALSE(voiceError(code).empty());
    CHECK_FALSE(std::filesystem::exists(marker));
}
