#include "SixFmPatches.h"
#include "plaits/dsp/fm/dx_units.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace octet::csound {
namespace {

/// One sine oscillator. The times are in seconds.
struct Sine {
    double ratio;
    double depth;           // 0 to 1 for a sine that you hear. Else the modulation in radians, up to 12
    double attack = 0.001;  // from silence to the full level
    double decay = 1.0;     // from the full level to `level`
    double level = 1.0;     // a part of the full level
    double fade = 1.0;      // from `level` to `sustain`
    double sustain = 0.0;   // a part of the full level, until the note ends
    double release = 0.15;  // the time for 60 dB
    int detune = 0;         // -7 to 7, in steps of 1.5 cents
};

struct Sound {
    int algorithm; // 1 to 32. algorithms.cc of the original has the connections
    int feedback;  // 0 to 7
    std::array<Sine, 6> sines; // the order of algorithms.cc: number 6 first
    int keyboard = 8;          // how much less the high notes are modulated
    double vibrato = 0.0;      // semitones
    double tremolo = 0.0;      // 0 to 1
    double lfoRate = 5.0;      // Hz
    double lfoDelay = 0.0;     // 0 to 1
    double pitchStart = 0.0;   // semitones above the note at the start
    double pitchTime = 0.05;   // seconds until the pitch is at the note
};

// Pairs of a modulator and a sine that you hear: 6 to 5, 4 to 3 and 2 to 1.
constexpr int kPairs = 5;

const std::array<Sound, kSixFmPatchCount>& sounds() {
    static const std::array<Sound, kSixFmPatchCount> list = {{
        // 0 electric piano: a short tine at the start, and a warm body
        {kPairs, 2,
         {{{14, 0.9, 0.001, 0.15, 0.2, 0.6, 0.0, 0.1},
           {1, 0.55, 0.001, 0.8, 0.5, 5.0, 0.0, 0.25},
           {1, 1.3, 0.001, 0.9, 0.45, 3.0, 0.05, 0.3},
           {1, 0.9, 0.001, 1.2, 0.5, 6.0, 0.0, 0.25, 1},
           {1, 0.8, 0.001, 1.5, 0.4, 3.0, 0.1, 0.3},
           {1, 0.7, 0.001, 1.0, 0.5, 6.0, 0.0, 0.25, -2}}},
         10},
        // 1 soft electric piano: almost no tine
        {kPairs, 0,
         {{{4, 0.25, 0.001, 0.2, 0.2, 0.8, 0.0, 0.1},
           {1, 0.35, 0.002, 0.8, 0.5, 5.0, 0.0, 0.3},
           {1, 0.7, 0.002, 0.8, 0.4, 3.0, 0.0, 0.3},
           {1, 0.95, 0.002, 1.4, 0.5, 6.0, 0.0, 0.3, 2},
           {2, 0.35, 0.002, 0.7, 0.3, 2.0, 0.0, 0.3},
           {1, 0.7, 0.002, 1.2, 0.5, 6.0, 0.0, 0.3, -2}}},
         10, 0.0, 0.35, 4.6},
        // 2 bright digital piano
        {kPairs, 4,
         {{{7, 1.3, 0.001, 0.2, 0.25, 1.0, 0.02, 0.1},
           {1, 0.6, 0.001, 0.7, 0.45, 4.0, 0.0, 0.2},
           {3, 1.6, 0.001, 0.5, 0.35, 2.0, 0.05, 0.2},
           {1, 0.8, 0.001, 0.9, 0.45, 5.0, 0.0, 0.2, 2},
           {1, 2.0, 0.001, 0.9, 0.35, 3.0, 0.05, 0.2},
           {1, 0.8, 0.001, 0.9, 0.45, 5.0, 0.0, 0.2, -3}}},
         12},
        // 3 funky clavinet: hollow and short
        {3, 6,
         {{{4, 2.2, 0.001, 0.08, 0.35, 0.5, 0.1, 0.05},
           {3, 2.0, 0.001, 0.12, 0.45, 0.8, 0.15, 0.05},
           {1, 0.8, 0.001, 0.35, 0.5, 1.6, 0.0, 0.06},
           {6, 1.2, 0.001, 0.05, 0.3, 0.4, 0.05, 0.05},
           {2, 2.4, 0.001, 0.2, 0.5, 1.0, 0.2, 0.05},
           {1, 0.9, 0.001, 0.35, 0.5, 1.6, 0.0, 0.06, 1}}},
         12},
        // 4 harpsichord: thin wires with an octave
        {kPairs, 7,
         {{{5, 3.0, 0.001, 0.3, 0.5, 1.5, 0.2, 0.05},
           {1, 0.7, 0.001, 0.6, 0.5, 2.5, 0.0, 0.08},
           {7, 2.2, 0.001, 0.2, 0.5, 1.5, 0.1, 0.05},
           {2, 0.5, 0.001, 0.5, 0.5, 2.0, 0.0, 0.08, 2},
           {4, 2.4, 0.001, 0.3, 0.5, 1.5, 0.2, 0.05},
           {1, 0.6, 0.001, 0.6, 0.5, 2.5, 0.0, 0.08, -2}}},
         12},
        // 5 tubular bell
        {kPairs, 0,
         {{{3.5, 2.0, 0.001, 1.5, 0.5, 5.0, 0.0, 2.0},
           {1, 0.8, 0.001, 1.5, 0.5, 7.0, 0.0, 2.5},
           {3.5, 1.6, 0.001, 1.0, 0.5, 4.0, 0.0, 2.0},
           {1, 0.7, 0.001, 1.5, 0.5, 7.0, 0.0, 2.5, 3},
           {7.07, 1.0, 0.001, 0.4, 0.3, 2.0, 0.0, 1.0},
           {2, 0.4, 0.001, 0.8, 0.4, 4.0, 0.0, 2.0, -2}}},
         8},
        // 6 glass bell: high and clean
        {kPairs, 0,
         {{{5.19, 1.0, 0.001, 0.5, 0.4, 2.5, 0.0, 1.5},
           {2, 0.7, 0.001, 0.8, 0.5, 5.0, 0.0, 2.0},
           {11.04, 0.6, 0.001, 0.2, 0.3, 1.0, 0.0, 0.8},
           {4, 0.4, 0.001, 0.4, 0.4, 3.0, 0.0, 1.5, 3},
           {2.76, 0.7, 0.001, 1.0, 0.5, 3.0, 0.0, 1.5},
           {1, 0.6, 0.001, 1.2, 0.5, 6.0, 0.0, 2.0, -2}}},
         10},
        // 7 gong: dark, and the high part comes a little later
        {18, 3,
         {{{1.41, 2.5, 0.25, 2.0, 0.6, 6.0, 0.0, 3.0},
           {2.76, 2.0, 0.12, 2.0, 0.6, 5.0, 0.0, 3.0},
           {0.5, 1.8, 0.05, 2.0, 0.6, 5.0, 0.0, 3.0},
           {3.61, 1.5, 0.2, 1.5, 0.5, 5.0, 0.0, 3.0},
           {1.73, 2.0, 0.05, 1.5, 0.6, 6.0, 0.0, 3.0},
           {1, 1.0, 0.004, 3.0, 0.5, 8.0, 0.0, 3.5}}},
         4},
        // 8 music box
        {kPairs, 0,
         {{{8.4, 0.9, 0.001, 0.06, 0.2, 0.4, 0.0, 0.3},
           {1, 0.6, 0.001, 0.5, 0.4, 2.0, 0.0, 1.0},
           {4, 0.6, 0.001, 0.2, 0.3, 0.8, 0.0, 0.5},
           {4, 0.45, 0.001, 0.3, 0.3, 1.2, 0.0, 0.6, 2},
           {2, 0.3, 0.001, 0.4, 0.4, 1.0, 0.0, 0.5},
           {2, 0.7, 0.001, 0.5, 0.4, 2.5, 0.0, 1.0, -1}}},
         10},
        // 9 marimba
        {kPairs, 0,
         {{{3.0, 0.8, 0.001, 0.03, 0.1, 0.1, 0.0, 0.05},
           {4, 0.35, 0.001, 0.06, 0.2, 0.2, 0.0, 0.1},
           {9.8, 0.7, 0.001, 0.02, 0.1, 0.05, 0.0, 0.05},
           {1, 0.35, 0.001, 0.12, 0.3, 0.5, 0.0, 0.2},
           {1, 0.35, 0.001, 0.1, 0.2, 0.4, 0.0, 0.1},
           {1, 1.0, 0.001, 0.25, 0.35, 0.9, 0.0, 0.3}}},
         6},
        // 10 vibraphone: a slow tremolo
        {kPairs, 0,
         {{{4, 0.3, 0.001, 0.2, 0.3, 1.0, 0.0, 0.8},
           {4, 0.3, 0.001, 0.4, 0.4, 2.0, 0.0, 0.8},
           {9.9, 0.3, 0.001, 0.04, 0.1, 0.2, 0.0, 0.2},
           {10, 0.08, 0.001, 0.1, 0.3, 0.6, 0.0, 0.3},
           {1, 0.3, 0.001, 1.0, 0.4, 3.0, 0.0, 1.0},
           {1, 1.0, 0.001, 1.5, 0.5, 6.0, 0.0, 1.5}}},
         8, 0.0, 0.5, 5.4},
        // 11 thumb piano: a round tone and a metal partial
        {kPairs, 2,
         {{{5.4, 1.0, 0.001, 0.05, 0.2, 0.3, 0.0, 0.1},
           {1, 0.45, 0.001, 0.7, 0.4, 2.0, 0.0, 0.4},
           {1, 0.4, 0.001, 0.1, 0.3, 0.4, 0.0, 0.2},
           {6.27, 0.25, 0.001, 0.3, 0.35, 0.9, 0.0, 0.3},
           {2, 0.8, 0.001, 0.4, 0.35, 1.2, 0.0, 0.3},
           {1, 1.0, 0.001, 0.8, 0.4, 2.6, 0.0, 0.4, 1}}},
         8},
        // 12 solid bass: a hard start and a round body
        {16, 5,
         {{{3, 1.5, 0.001, 0.08, 0.2, 0.5, 0.02, 0.05},
           {1, 1.6, 0.001, 0.15, 0.4, 0.8, 0.15, 0.05},
           {5, 1.0, 0.001, 0.03, 0.1, 0.2, 0.0, 0.05},
           {2, 1.2, 0.001, 0.08, 0.3, 0.6, 0.1, 0.05},
           {1, 2.2, 0.001, 0.25, 0.45, 1.0, 0.25, 0.05},
           {1, 1.0, 0.002, 0.5, 0.8, 2.0, 0.6, 0.06}}},
         6},
        // 13 rubber bass: a short pluck without sustain
        {16, 3,
         {{{2, 1.0, 0.001, 0.05, 0.2, 0.2, 0.0, 0.05},
           {1, 1.0, 0.001, 0.08, 0.3, 0.3, 0.0, 0.05},
           {3, 0.8, 0.001, 0.03, 0.2, 0.2, 0.0, 0.05},
           {1, 1.6, 0.001, 0.06, 0.3, 0.3, 0.0, 0.05},
           {0.5, 1.8, 0.001, 0.12, 0.4, 0.5, 0.05, 0.05},
           {1, 1.0, 0.002, 0.2, 0.6, 0.7, 0.0, 0.08}}},
         6},
        // 14 growl bass: strong feedback that opens slowly
        {16, 7,
         {{{1, 3.0, 0.08, 0.6, 0.6, 1.5, 0.4, 0.06},
           {1, 2.4, 0.05, 0.5, 0.6, 1.5, 0.4, 0.06},
           {2, 1.5, 0.02, 0.4, 0.5, 1.0, 0.3, 0.06},
           {1, 2.0, 0.03, 0.5, 0.6, 1.0, 0.4, 0.06},
           {2, 2.4, 0.06, 0.6, 0.7, 1.5, 0.5, 0.06, 3},
           {1, 1.0, 0.003, 0.5, 0.9, 2.0, 0.8, 0.08}}},
         6,
         0.0, 0.3, 3.0},
        // 15 sub bass with a click
        {kPairs, 0,
         {{{6, 1.2, 0.001, 0.012, 0.1, 0.03, 0.0, 0.03},
           {2, 0.25, 0.001, 0.02, 0.2, 0.05, 0.0, 0.03},
           {1, 0.2, 0.002, 0.3, 0.6, 1.0, 0.4, 0.06},
           {1, 0.4, 0.002, 1.0, 0.9, 3.0, 0.8, 0.08},
           {1, 0.25, 0.002, 0.2, 0.6, 1.0, 0.4, 0.06},
           {1, 1.0, 0.002, 1.0, 0.9, 3.0, 0.8, 0.08}}},
         4},
        // 16 brass section: brighter while it becomes louder
        {22, 6,
         {{{1, 3.4, 0.07, 0.3, 0.75, 1.0, 0.65, 0.1},
           {1, 0.8, 0.04, 0.3, 0.9, 1.0, 0.85, 0.12, 3},
           {1, 0.8, 0.045, 0.3, 0.9, 1.0, 0.85, 0.12, -3},
           {1, 0.7, 0.05, 0.3, 0.9, 1.0, 0.85, 0.12, 6},
           {1, 2.6, 0.09, 0.4, 0.7, 1.0, 0.6, 0.1},
           {1, 0.8, 0.05, 0.3, 0.9, 1.0, 0.85, 0.12, -5}}},
         8,
         0.12, 0.0, 5.0, 0.6},
        // 17 soft horn
        {kPairs, 2,
         {{{1, 0.9, 0.12, 0.5, 0.8, 1.0, 0.7, 0.12},
           {1, 0.8, 0.07, 0.4, 0.9, 1.0, 0.85, 0.15},
           {2, 0.35, 0.15, 0.5, 0.7, 1.0, 0.5, 0.12},
           {1, 0.6, 0.08, 0.4, 0.9, 1.0, 0.85, 0.15, 2},
           {1, 1.3, 0.1, 0.4, 0.6, 1.0, 0.5, 0.12},
           {1, 0.7, 0.07, 0.4, 0.9, 1.0, 0.85, 0.15, -2}}},
         10,
         0.1, 0.0, 4.8, 0.7},
        // 18 string pad: slow and wide
        {kPairs, 6,
         {{{1, 1.9, 0.6, 1.0, 0.9, 2.0, 0.85, 0.6},
           {1, 0.8, 0.45, 1.0, 0.95, 2.0, 0.95, 0.8, 5},
           {2, 1.0, 0.8, 1.0, 0.9, 2.0, 0.85, 0.6},
           {1, 0.8, 0.5, 1.0, 0.95, 2.0, 0.95, 0.8, -5},
           {1, 1.6, 0.7, 1.0, 0.9, 2.0, 0.85, 0.6},
           {2, 0.4, 0.6, 1.0, 0.95, 2.0, 0.95, 0.8, 1}}},
         10,
         0.1, 0.0, 4.5, 0.5},
        // 19 glass pad: a high start, then a slow tone
        {kPairs, 0,
         {{{5.02, 0.9, 0.002, 1.2, 0.4, 3.0, 0.15, 1.0},
           {2, 0.4, 0.004, 1.5, 0.6, 3.0, 0.4, 1.2, 4},
           {1, 0.8, 0.9, 1.0, 0.9, 2.0, 0.8, 1.0},
           {1, 0.9, 0.5, 1.0, 0.95, 2.0, 0.95, 1.3, -4},
           {3, 0.5, 1.2, 1.0, 0.8, 2.0, 0.7, 1.0},
           {1, 0.7, 0.6, 1.0, 0.95, 2.0, 0.95, 1.3, 4}}},
         10,
         0.0, 0.25, 0.4},
        // 20 choir: two groups of partials, as a sung vowel
        {kPairs, 0,
         {{{1, 0.7, 0.3, 1.0, 0.95, 2.0, 0.9, 0.4},
           {3, 0.3, 0.25, 1.0, 0.95, 2.0, 0.95, 0.5, 4},
           {1, 0.6, 0.35, 1.0, 0.95, 2.0, 0.9, 0.4},
           {6, 0.1, 0.3, 1.0, 0.95, 2.0, 0.9, 0.5, -4},
           {1, 0.9, 0.25, 1.0, 0.95, 2.0, 0.9, 0.4},
           {1, 1.0, 0.2, 1.0, 0.95, 2.0, 0.95, 0.5, -1}}},
         12,
         0.18, 0.1, 5.2, 0.4},
        // 21 drawbar organ
        {32, 0,
         {{{0.5, 0.6, 0.004, 1.0, 1.0, 1.0, 1.0, 0.05},
           {1, 0.8, 0.004, 1.0, 1.0, 1.0, 1.0, 0.05, 1},
           {1.5, 0.5, 0.004, 1.0, 1.0, 1.0, 1.0, 0.05},
           {2, 0.5, 0.004, 1.0, 1.0, 1.0, 1.0, 0.05, -1},
           {4, 0.25, 0.004, 1.0, 1.0, 1.0, 1.0, 0.05, 1},
           {3, 0.4, 0.002, 0.15, 0.1, 0.3, 0.0, 0.05}}},
         0,
         0.1, 0.0, 6.4},
        // 22 flute: almost a sine, with a short breath at the start
        {kPairs, 7,
         {{{5.3, 1.6, 0.01, 0.08, 0.15, 0.4, 0.04, 0.08},
           {2, 0.1, 0.02, 0.1, 0.35, 1.0, 0.3, 0.12},
           {1, 0.3, 0.1, 1.0, 0.9, 1.0, 0.85, 0.12},
           {1, 0.9, 0.06, 1.0, 0.95, 1.0, 0.95, 0.15},
           {1, 0.2, 0.08, 1.0, 0.9, 1.0, 0.85, 0.12},
           {2, 0.2, 0.08, 1.0, 0.95, 1.0, 0.9, 0.15, 2}}},
         10,
         0.22, 0.15, 5.0, 0.6},
        // 23 reed: only odd partials, as a clarinet
        {kPairs, 3,
         {{{2, 1.6, 0.05, 0.5, 0.85, 1.0, 0.8, 0.1},
           {1, 0.8, 0.03, 1.0, 0.95, 1.0, 0.95, 0.1},
           {2, 1.0, 0.07, 0.5, 0.85, 1.0, 0.8, 0.1},
           {3, 0.3, 0.05, 1.0, 0.9, 1.0, 0.9, 0.1, 1},
           {4, 0.5, 0.05, 0.5, 0.8, 1.0, 0.7, 0.1},
           {1, 0.6, 0.035, 1.0, 0.95, 1.0, 0.95, 0.1, -1}}},
         10,
         0.12, 0.0, 5.0, 0.7},
        // 24 long koto: a plucked string that becomes darker
        {3, 5,
         {{{3, 1.8, 0.001, 0.1, 0.4, 0.8, 0.03, 0.2},
           {2, 1.4, 0.001, 0.25, 0.4, 1.2, 0.05, 0.3},
           {1, 0.8, 0.001, 0.5, 0.45, 3.0, 0.0, 0.5, 2},
           {5, 1.0, 0.001, 0.05, 0.3, 0.4, 0.0, 0.1},
           {1, 1.8, 0.001, 0.3, 0.4, 1.5, 0.05, 0.3},
           {1, 0.9, 0.001, 0.5, 0.45, 3.0, 0.0, 0.5, -1}}},
         10,
         0.0, 0.0, 5.0, 0.0, 0.35, 0.09},
        // 25 steel drum
        {kPairs, 0,
         {{{1.72, 1.5, 0.004, 0.25, 0.4, 0.8, 0.0, 0.3},
           {1, 0.7, 0.001, 0.4, 0.4, 1.3, 0.0, 0.4},
           {2, 1.2, 0.03, 0.2, 0.4, 0.7, 0.0, 0.3},
           {2, 0.6, 0.004, 0.35, 0.4, 1.0, 0.0, 0.4, 3},
           {1.31, 0.9, 0.001, 0.12, 0.3, 0.4, 0.0, 0.2},
           {3, 0.3, 0.002, 0.2, 0.3, 0.7, 0.0, 0.3, -3}}},
         8,
         0.0, 0.15, 5.6},
        // 26 log drum: a deep wooden tone with a fast fall of the pitch
        {kPairs, 2,
         {{{2.4, 1.6, 0.001, 0.025, 0.2, 0.1, 0.0, 0.05},
           {1, 0.5, 0.001, 0.15, 0.4, 0.5, 0.0, 0.1},
           {1, 1.5, 0.001, 0.06, 0.3, 0.3, 0.02, 0.1},
           {1, 0.9, 0.001, 0.4, 0.6, 1.0, 0.0, 0.12},
           {0.5, 0.6, 0.001, 0.12, 0.4, 0.5, 0.05, 0.1},
           {1, 0.8, 0.001, 0.4, 0.6, 1.0, 0.0, 0.12}}},
         6,
         0.0, 0.0, 5.0, 0.0, 9.0, 0.045},
        // 27 tribal drum: a skin with a falling pitch and partials that are not harmonic
        {kPairs, 5,
         {{{1.5, 2.5, 0.001, 0.03, 0.25, 0.12, 0.0, 0.05},
           {1.59, 0.45, 0.001, 0.08, 0.3, 0.25, 0.0, 0.1},
           {2.14, 1.4, 0.001, 0.03, 0.2, 0.15, 0.0, 0.05},
           {1, 1.0, 0.001, 0.18, 0.4, 0.5, 0.0, 0.15},
           {3.7, 1.8, 0.001, 0.015, 0.2, 0.06, 0.0, 0.03},
           {2.3, 0.3, 0.001, 0.05, 0.3, 0.15, 0.0, 0.08}}},
         4,
         0.0, 0.0, 5.0, 0.0, 5.0, 0.07},
        // 28 metal percussion: short and without a clear pitch
        {18, 7,
         {{{3.73, 4.0, 0.001, 0.05, 0.5, 0.3, 0.0, 0.1},
           {2.41, 3.0, 0.001, 0.06, 0.5, 0.3, 0.0, 0.1},
           {5.13, 3.0, 0.001, 0.04, 0.5, 0.3, 0.0, 0.1},
           {1.38, 3.0, 0.001, 0.08, 0.5, 0.3, 0.0, 0.1},
           {6.27, 2.0, 0.001, 0.03, 0.4, 0.2, 0.0, 0.1},
           {4.19, 1.0, 0.001, 0.06, 0.35, 0.35, 0.0, 0.15}}},
         0},
        // 29 buzzing string: the partials move while it rings
        {3, 6,
         {{{7, 1.2, 0.02, 0.5, 0.7, 2.0, 0.1, 0.3},
           {1, 2.0, 0.05, 0.8, 0.6, 2.5, 0.1, 0.3},
           {1, 0.7, 0.001, 0.8, 0.5, 4.0, 0.0, 0.6, 3},
           {3, 1.6, 0.001, 0.15, 0.5, 1.5, 0.05, 0.3},
           {1, 2.8, 0.03, 0.6, 0.6, 2.5, 0.1, 0.3},
           {1, 0.9, 0.001, 0.8, 0.5, 4.0, 0.0, 0.6, -2}}},
         10,
         0.0, 0.0, 5.0, 0.0, 0.5, 0.12},
        // 30 wide lead: three saws from feedback
        {kPairs, 7,
         {{{1, 2.6, 0.003, 0.8, 0.85, 1.0, 0.8, 0.08},
           {1, 0.8, 0.003, 1.0, 0.95, 1.0, 0.95, 0.1, 6},
           {1, 2.2, 0.003, 0.8, 0.85, 1.0, 0.8, 0.08},
           {1, 0.8, 0.003, 1.0, 0.95, 1.0, 0.95, 0.1, -6},
           {2, 1.8, 0.003, 0.8, 0.85, 1.0, 0.8, 0.08},
           {1, 0.7, 0.003, 1.0, 0.95, 1.0, 0.95, 0.1}}},
         8,
         0.15, 0.0, 5.5, 0.6},
        // 31 ice drone: very slow changes of partials that are not harmonic
        {kPairs, 3,
         {{{2.76, 1.4, 2.5, 3.0, 0.5, 4.0, 0.7, 1.5},
           {1, 0.7, 0.8, 2.0, 0.9, 3.0, 0.8, 2.0, 5},
           {5.4, 0.9, 1.2, 2.0, 0.3, 4.0, 0.6, 1.5},
           {2, 0.4, 1.5, 3.0, 0.6, 3.0, 0.7, 2.0, -5},
           {1.5, 1.0, 1.8, 2.5, 0.6, 3.0, 0.5, 1.5},
           {1, 0.7, 0.6, 2.0, 0.9, 3.0, 0.8, 2.0, -3}}},
         10,
         0.08, 0.3, 0.3},
    }};
    return list;
}

constexpr double kRate = 44100.0; // the envelopes of the original are for this rate
constexpr double kOneOctave = 6.0206; // dB. The unit of the envelopes is a factor of two

std::uint8_t number(double value, int highest = 99) {
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(value)), 0, highest));
}

/// The number whose speed is the nearest one, for a speed in factors of two for each second.
std::uint8_t rateFor(double speed) {
    int best = 0;
    double smallest = 1.0e9;
    for (int rate = 0; rate <= 99; ++rate) {
        const double error = std::abs(std::log2(plaits::fm::OperatorEnvelopeIncrement(rate) * kRate / speed));
        if (error < smallest) {
            smallest = error;
            best = rate;
        }
    }
    return static_cast<std::uint8_t>(best);
}

/// A step of the level numbers has 0.7526 dB.
double levelSteps(double factor) {
    return 20.0 * std::log10(std::max(factor, 1.0e-6)) / 0.7526;
}

double decibels(double level) {
    return -20.0 * std::log10(std::max(level, 0.001));
}

plaits::fm::Patch::Operator makeOperator(const Sine& sine, bool isModulator, int keyboard) {
    plaits::fm::Patch::Operator made{};
    // Level 99 is a modulation of 2 periods, thus 12.57 radians.
    const double full = isModulator ? sine.depth / 12.57 : sine.depth;
    made.level = sine.depth > 0.0 ? number(99.0 + levelSteps(full)) : std::uint8_t{0};
    const auto fall = [](double from, double to, double seconds) {
        return rateFor(std::max(decibels(to) - decibels(from), 0.5) / kOneOctave / seconds);
    };
    const std::array rates = {rateFor(1.1 / sine.attack), fall(1.0, sine.level, sine.decay),
                              fall(sine.level, sine.sustain, sine.fade),
                              // At a middle `kdecay`, the original makes the release three times longer.
                              rateFor(3.0 * 60.0 / kOneOctave / sine.release)};
    const std::array levels = {std::uint8_t{99}, number(99.0 + levelSteps(sine.level)),
                               sine.sustain > 0.0 ? number(99.0 + levelSteps(sine.sustain)) : std::uint8_t{0},
                               std::uint8_t{0}};
    std::ranges::copy(rates, made.envelope.rate);
    std::ranges::copy(levels, made.envelope.level);
    made.keyboard_scaling.break_point = 45; // C4
    made.keyboard_scaling.right_depth = isModulator ? static_cast<std::uint8_t>(keyboard) : std::uint8_t{0};
    made.rate_scaling = 2; // high notes are shorter
    const double coarse = std::max(std::floor(sine.ratio), 0.5);
    made.coarse = static_cast<std::uint8_t>(coarse); // 0 is a ratio of 0.5
    made.fine = number((sine.ratio / coarse - 1.0) * 100.0);
    made.detune = static_cast<std::uint8_t>(7 + sine.detune);
    return made;
}

/// The oscillators that you hear, for the algorithms of the sounds. Number 6 is the first one.
std::array<bool, 6> isHeard(int algorithm) {
    switch (algorithm) {
    case 3:
        return {false, false, true, false, false, true};
    case 16:
    case 18:
        return {false, false, false, false, false, true};
    case 22:
        return {false, true, true, true, false, true};
    case 32:
        return {true, true, true, true, true, true};
    default: // kPairs
        return {false, true, false, true, false, true};
    }
}

plaits::fm::Patch makePatch(const Sound& sound) {
    plaits::fm::Patch patch{};
    const std::array<bool, 6> heard = isHeard(sound.algorithm);
    for (std::size_t i = 0; i < sound.sines.size(); ++i) {
        patch.op[i] = makeOperator(sound.sines[i], !heard[i], sound.keyboard);
        if (heard[i] && sound.tremolo > 0.0)
            patch.op[i].amp_mod_sensitivity = 2;
    }
    patch.algorithm = static_cast<std::uint8_t>(sound.algorithm - 1);
    patch.feedback = static_cast<std::uint8_t>(sound.feedback);
    patch.reset_phase = 1;

    // The level 50 is the pitch of the note, and 32 steps are one octave.
    const std::uint8_t start = number(50.0 + sound.pitchStart * 32.0 / 12.0);
    std::uint8_t pitchRate = 99;
    if (sound.pitchStart > 0.0)
        while (pitchRate > 1 && plaits::fm::PitchEnvelopeIncrement(pitchRate) * kRate >
                                    sound.pitchStart / 12.0 / sound.pitchTime)
            --pitchRate;
    // The envelope starts at its last level, so this level is also the start. The last rate is slow, or the
    // pitch would move up again in the release.
    const std::array<std::uint8_t, 4> pitchRates = {99, pitchRate, 99, 0};
    const std::array<std::uint8_t, 4> pitchLevels = {start, 50, 50, start};
    std::ranges::copy(pitchRates, patch.pitch_envelope.rate);
    std::ranges::copy(pitchLevels, patch.pitch_envelope.level);

    int rate = 0;
    while (rate < 99 && plaits::fm::LFOFrequency(rate) < sound.lfoRate)
        ++rate;
    patch.modulations.rate = static_cast<std::uint8_t>(rate);
    patch.modulations.delay = number(99.0 * sound.lfoDelay);
    patch.modulations.waveform = 4; // a sine
    patch.modulations.reset_phase = 1;
    patch.modulations.pitch_mod_sensitivity = 3;
    // The depth 99 moves the pitch by 0.26 / 2 octaves up and down.
    patch.modulations.pitch_mod_depth = number(sound.vibrato / (12.0 * 0.2578 / 2.0) * 100.0);
    patch.modulations.amp_mod_depth = number(sound.tremolo * 99.0);
    patch.transpose = 24;
    patch.active_operators = 0x3F;
    return patch;
}

} // namespace

const std::array<plaits::fm::Patch, kSixFmPatchCount>& sixFmPatches() {
    static const std::array<plaits::fm::Patch, kSixFmPatchCount> patches = [] {
        std::array<plaits::fm::Patch, kSixFmPatchCount> made;
        std::ranges::transform(sounds(), made.begin(), makePatch);
        return made;
    }();
    return patches;
}

} // namespace octet::csound
