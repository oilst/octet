// A small replacement for the plug-in interface that the Airwindows effects expect. airwindows.h includes it.
// This file is not from Airwindows. It has only the names that the originals use, and it needs no memory from
// the system: the opcodes make their state again on the audio thread (H7).
#pragma once
#include <math.h>
#include <set>
#include <stdint.h>
#include <stdlib.h>
#include <string>

/// The random state of the opcode that runs on this thread. The backend has this function.
extern "C" uint32_t* octet_random_state();

namespace airwindows {

/// The originals find this namespace before the real one. Each of them has a set of names for the host, which
/// would take memory from the system.
namespace std {
struct string {};
template <typename Item>
struct set {
    void insert(const char*) {}
    int find(const char*) const { return 0; }
    int end() const { return 0; }
};
} // namespace std

/// The originals take their first random numbers from this function and not from the C library (H3).
inline int rand() {
    uint32_t& state = *octet_random_state();
    state = state * 1664525U + 1013904223U;
    return static_cast<int>(state >> 1);
}

using VstInt32 = int;
using audioMasterCallback = void*;
enum VstPlugCategory { kPlugCategEffect };
enum { kVstMaxProgNameLen = 1, kVstMaxParamStrLen = 1, kVstMaxProductStrLen = 1, kVstMaxVendorStrLen = 1 };

inline void vst_strncpy(char*, const char*, int) {}
inline void float2string(float, char*, int) {}

class AudioEffect {};

class AudioEffectX : public AudioEffect {
public:
    AudioEffectX(audioMasterCallback, int, int) {}
    float getSampleRate() const { return sampleRate_; }
    void setSampleRate(float sampleRate) { sampleRate_ = sampleRate; }

protected:
    void setNumInputs(int) {}
    void setNumOutputs(int) {}
    void setUniqueID(int) {}
    void canProcessReplacing() {}
    void canDoubleReplacing() {}
    void programsAreChunks(bool) {}

private:
    float sampleRate_ = 48000.0F;
};

} // namespace airwindows
