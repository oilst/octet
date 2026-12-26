#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
typedef int32_t VstInt32; typedef void* audioMasterCallback;
enum VstPlugCategory { kPlugCategEffect = 1 };
enum { kVstMaxParamStrLen = 64, kVstMaxProgNameLen = 64, kVstMaxProductStrLen = 64, kVstMaxVendorStrLen = 64 };
inline void vst_strncpy(char* d, const char* s, int n) { strncpy(d, s, n); }
inline void float2string(float v, char* t, int n) { snprintf(t, n, "%f", v); }
class AudioEffect { public: virtual ~AudioEffect() {}
  virtual void setParameter(VstInt32, float) {} virtual void processReplacing(float**, float**, VstInt32) {}
  virtual void getParameterName(VstInt32, char*) {} };
class AudioEffectX : public AudioEffect { public:
  AudioEffectX(audioMasterCallback, int, int) {}
  void setNumInputs(int) {} void setNumOutputs(int) {} void setUniqueID(int) {} void canProcessReplacing() {}
  void canDoubleReplacing() {} void programsAreChunks(bool = true) {}
  float getSampleRate() { return 48000.0f; }
  virtual bool getEffectName(char*) { return false; } virtual VstPlugCategory getPlugCategory() { return kPlugCategEffect; }
  virtual bool getProductString(char*) { return false; } virtual bool getVendorString(char*) { return false; }
  virtual VstInt32 getVendorVersion() { return 0; } virtual void processDoubleReplacing(double**, double**, VstInt32) {}
  virtual void getProgramName(char*) {} virtual void setProgramName(char*) {}
  virtual VstInt32 getChunk(void**, bool) { return 0; } virtual VstInt32 setChunk(void*, VstInt32, bool) { return 0; }
  virtual float getParameter(VstInt32) { return 0; } virtual void getParameterLabel(VstInt32, char*) {}
  virtual void getParameterDisplay(VstInt32, char*) {} virtual VstInt32 canDo(char*) { return 0; } };
