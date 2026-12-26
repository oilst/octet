# Sixteen changes of the pinned sound modules (F8, F10). You can run this script more than once.
#
# 1. All modules share one global random state. Then two passes of the same notes are not equal (H3), and two tracks
#    on two threads write to the same variable. The script takes the state from the function octet_random_state of
#    Octet, which gives the state of the opcode that runs on this thread.
# 2. The script removes the FM patches and the spoken words. They come from other products, and their rights are not
#    clear. The sound code stays.
# 3. The script puts back a line of the stretch mode. The original lost it when two people removed a double line at
#    the same time. Without the line, this mode is silent.
# 4. At the last value of a table, the original also reads the value after it and multiplies it by zero. The script
#    removes this read outside the table.
# 5. A jump of the pitch makes the path of the wave terrain larger than the terrain, and the original then reads
#    outside its tables. The script limits the path.
# 6. The echo of the looping delay starts with a time of 0 and needs two seconds to reach its time. During this
#    time, its pitch is wrong. The script starts it with the correct time.
# 7. The tape of Beads runs at 48 kHz, as its other qualities, because one opcode has one sample rate. Its wobble then
#    had only half of its depth, so the script calculates it in seconds. The delay line of the wobble gets longer.
# 8. The echo of Beads starts after 1.5 seconds, because the module first changes to its delay mode. The script adds a
#    function that starts in this mode.
# 9. A filter for the noise of the knob makes the time of this echo 3 percent too short, or too long after a change.
#    The script removes this filter.
# 10. The definition TEST makes the grain synth of Beads print a line for each grain that it steals. The script removes
#    this line, because the audio thread cannot use a file (H7).
# 11. A loud, bright sound is a little above 1 after the filter for the higher sample rate, and the wave folder of Warps
#    then reads outside its table. The script limits the position.
# 12. The delay lines of CloudSeed have a constant size for 192 kHz and for a room of any size. A stereo reverb then
#    needs 65 MB, and a track has 64 MB. Octet uses one size of the room at 48 kHz, so the script makes them shorter.
# 13. CloudSeed makes a std::vector of random numbers for each change of an argument. The script makes arrays (H7).
# 14. CloudSeed takes the start of its slow movements from std::rand(). The script takes them from the state of the
#    opcode, as in change 1.
# 15. CloudSeed does not build without the names of its plug-in. The script sets the block size to the 128 samples that
#    Octet uses, and it removes a function that makes text. The preset becomes inline, so two files can include it.
# 16. The low-pass filter of CloudSeed keeps an old sample while it is off. This sample makes a click when the filter
#    goes on. The script lets the filter follow the sound.
#
#     cmake -DMODULES_DIR=<folder of the sources> -DPART=<eurorack|stmlib|cloudseed> -P PatchModules.cmake
#
# CMake runs the script again after each change of it (see SCRIPT_HASH in Modules.cmake). It first gets the original
# files back. Modules.cmake also looks for the mark.
set(_mark "octet-modules-patch-5")

function(octet_restore)
    if(EXISTS "${MODULES_DIR}/.git")
        execute_process(COMMAND git checkout --quiet -- ${ARGN} WORKING_DIRECTORY "${MODULES_DIR}"
            COMMAND_ERROR_IS_FATAL ANY)
    endif()
endfunction()

macro(octet_read file)
    set(_source "${MODULES_DIR}/${file}")
    if(NOT EXISTS "${_source}")
        message(FATAL_ERROR "Octet: PatchModules.cmake does not find ${_source}. Set MODULES_DIR.")
    endif()
    file(READ "${_source}" _text)
    string(FIND "${_text}" "${_mark}" _found)
endmacro()

# Replaces the text from `first` up to and including `last`. Both must be in _text.
function(octet_replace_range first last new)
    string(FIND "${_text}" "${first}" begin)
    string(FIND "${_text}" "${last}" end REVERSE)
    if(begin EQUAL -1 OR end LESS begin)
        message(FATAL_ERROR "Octet: PatchModules.cmake does not fit this version of the modules. "
                            "This file is not changed: ${_source}")
    endif()
    string(LENGTH "${last}" length)
    math(EXPR end "${end} + ${length}")
    string(SUBSTRING "${_text}" 0 ${begin} before)
    string(SUBSTRING "${_text}" ${end} -1 after)
    file(WRITE "${_source}" "${before}${new}${after}")
endfunction()

if(PART STREQUAL "stmlib")
    octet_restore(utils/random.h dsp/dsp.h)
    octet_read("utils/random.h")
    if(_found EQUAL -1)
        octet_replace_range("namespace stmlib {" "  static uint32_t rng_state_;\n"
"// ${_mark}: the state belongs to the opcode that runs on this thread.
extern \"C\" uint32_t* octet_random_state();

namespace stmlib {

class Random {
 public:
  static inline uint32_t state() { return *octet_random_state(); }

  static inline void Seed(uint32_t seed) {
    *octet_random_state() = seed;
  }

  static inline uint32_t GetWord() {
    uint32_t* state = octet_random_state();
    *state = *state * 1664525L + 1013904223L;
    return *state;
  }

  static inline int16_t GetSample() {
    return static_cast<int16_t>(GetWord() >> 16);
  }

  static inline float GetFloat() {
    return static_cast<float>(GetWord()) / 4294967296.0f;
  }

 private:
")
    endif()
    octet_read("dsp/dsp.h")
    if(_found EQUAL -1)
        set(_start "inline float Interpolate(const float* table, float index, float size) {
  index *= size;
  MAKE_INTEGRAL_FRACTIONAL(index)
  float a = table[index_integral];
")
        set(_old "${_start}  float b = table[index_integral + 1];\n")
        octet_replace_range("${_old}" "${_old}"
"// ${_mark}: no read after the end of the table
${_start}  float b = table[index_integral + (index_fractional != 0.0f ? 1 : 0)];
")
    endif()
elseif(PART STREQUAL "eurorack")
    octet_restore(plaits/resources.cc plaits/dsp/speech/lpc_speech_synth_words.cc
        plaits/dsp/speech/lpc_speech_synth_phonemes.cc plaits/dsp/engine2/wave_terrain_engine.cc
        clouds/dsp/window.h clouds/dsp/looping_sample_player.h beads/dsp/processor.h beads/dsp/delay_controller.cc
        beads/dsp/fx/wow_and_flutter.h beads/dsp/wavetable_granular_player.h warps/dsp/modulator.cc)
    octet_read("plaits/resources.cc")
    if(_found EQUAL -1)
        octet_replace_range("const uint8_t syx_bank_0[] = {" "  syx_bank_2,\n};\n"
            "// ${_mark}: the FM patches are not in Octet.\n")
    endif()
    octet_read("plaits/dsp/speech/lpc_speech_synth_words.cc")
    if(_found EQUAL -1)
        octet_replace_range("const uint8_t bank_0[] = {" "  { bank_4, 4802 },\n};\n"
"// ${_mark}: the spoken words are not in Octet.
const LPCSpeechSynthWordBankData word_banks_[LPC_SPEECH_SYNTH_NUM_WORD_BANKS] = { };
")
    endif()
    octet_read("plaits/dsp/speech/lpc_speech_synth_phonemes.cc")
    if(_found EQUAL -1)
        octet_replace_range("  LPCSpeechSynthController::phonemes_[kLPCSpeechSynthNumPhonemes] = {" "  }\n};\n"
"  LPCSpeechSynthController::phonemes_[kLPCSpeechSynthNumPhonemes] = { };
// ${_mark}: the source does not tell the origin of this table, and no opcode uses it.
")
    endif()
    octet_read("plaits/dsp/engine2/wave_terrain_engine.cc")
    if(_found EQUAL -1)
        octet_replace_range("      const float x = path_x[ij] * (1.0f - fabsf(x_offset)) + x_offset;"
            "    aux[i] = Sine(1.0f + 0.5f * kScale * aux_s);\n"
"      // ${_mark}: the path stays on the terrain.
      const float x = max(-1.0f, min(0.9999f,
          path_x[ij] * (1.0f - fabsf(x_offset)) + x_offset));
      const float y = max(-1.0f, min(0.9999f, path_y[ij]));
      ++ij;

      const float z0 = Terrain(x, y, z_integral);
      const float z1 = Terrain(x, y, z_integral + 1);
      const float z = (z0 + (z1 - z0) * z_fractional);
      out_s += z;
      aux_s += y + z;
    }
    out[i] = kScale * out_s;
    aux[i] = Sine(5.0f + 0.5f * kScale * aux_s);
")
    endif()
    octet_read("clouds/dsp/looping_sample_player.h")
    if(_found EQUAL -1)
        set(_start "    int32_t max_delay = buffer->size() - kCrossfadeDuration;\n")
        octet_replace_range("${_start}" "${_start}"
"${_start}    if (current_delay_ == 0.0f) { // ${_mark}
      current_delay_ = parameters.position * max_delay;
    }
")
    endif()
    octet_read("clouds/dsp/window.h")
    if(_found EQUAL -1)
        octet_replace_range("    phase_ = 0;\n    regenerated_ = false;\n" "    phase_ = 0;\n    regenerated_ = false;\n"
"    phase_ = 0;
    done_ = false; // ${_mark}
    regenerated_ = false;
")
    endif()
    octet_read("beads/dsp/processor.h")
    if(_found EQUAL -1)
        octet_replace_range("#define ENABLE_HARDWARE_24K\n" "#define ENABLE_HARDWARE_24K\n"
            "// ${_mark}: Octet does not set it.\n")
        file(READ "${_source}" _text)
        octet_replace_range("  void Configure(Media media, bool mono);\n" "  void Configure(Media media, bool mono);\n"
"  void Configure(Media media, bool mono);
  void StartDelayMode() { delay_mode_transition_ = 1.5f; }
")
    endif()
    octet_read("beads/dsp/delay_controller.cc")
    if(_found EQUAL -1)
        octet_replace_range("  density_filter_.Init(kFilterCoefficient);\n" "  density_filter_.Init(kFilterCoefficient);\n"
            "  density_filter_.Init(0.0f); // ${_mark}\n")
    endif()
    octet_read("beads/dsp/fx/wow_and_flutter.h")
    if(_found EQUAL -1)
        set(_start "    const float delay = 1.0f + (105.0f * wow + 17.0f * flutter) * amount")
        octet_replace_range("${_start};\n" "${_start};\n"
"    // ${_mark}: the numbers are samples at 24 kHz.
${_start} *
        (1.0f / 24000.0f) / one_hertz_;
")
        file(READ "${_source}" _text)
        octet_replace_range("  stmlib::DelayLine<float, 128>" "  stmlib::DelayLine<float, 128>"
            "  stmlib::DelayLine<float, 256>")
    endif()
    octet_read("beads/dsp/wavetable_granular_player.h")
    if(_found EQUAL -1)
        octet_replace_range("#ifdef TEST\n" "#endif  // TEST\n" "      // ${_mark}: no text on the audio thread\n")
    endif()
    octet_read("warps/dsp/modulator.cc")
    if(_found EQUAL -1)
        set(_start "  sum *= 0.02f + parameter;\n")
        octet_replace_range("${_start}" "${_start}"
"${_start}  CONSTRAIN(sum, -2.294f, 2.294f); // ${_mark}: the table ends at 2.295
")
    endif()
elseif(PART STREQUAL "cloudseed")
    octet_restore(Parameters.h Programs.h DSP/Utils.h DSP/RandomBuffer.h DSP/AllpassDiffuser.h DSP/ModulatedAllpass.h
        DSP/ModulatedDelay.h DSP/MultitapDelay.h DSP/DelayLine.h DSP/ReverbChannel.h)
    octet_read("DSP/Utils.h")
    if(_found EQUAL -1)
        octet_replace_range("namespace Cloudseed\n{\n" "namespace Cloudseed\n{\n"
"// ${_mark}: the state belongs to the opcode that runs on this thread.
extern \"C\" uint32_t* octet_random_state();

namespace Cloudseed
{
    const int BUFFER_SIZE = 128;

    /// In place of std::rand(). The highest number is INT32_MAX.
    inline int Random()
    {
        uint32_t* state = octet_random_state();
        *state = *state * 1664525U + 1013904223U;
        return (int)(*state >> 1);
    }

")
    endif()
    octet_read("DSP/ModulatedDelay.h")
    if(_found EQUAL -1)
        octet_replace_range("DelayBufferSize = 192000 * 2;" "DelayBufferSize = 192000 * 2;"
            "DelayBufferSize = 7168; // ${_mark}: 149 ms at 48 kHz")
        file(READ "${_source}" _text)
        octet_replace_range("std::rand() / (float)RAND_MAX" "std::rand() / (float)RAND_MAX"
            "Random() / (float)INT32_MAX")
    endif()
    octet_read("DSP/ModulatedAllpass.h")
    if(_found EQUAL -1)
        octet_replace_range("DelayBufferSize = 19200; // 100ms at 192Khz" "DelayBufferSize = 19200; // 100ms at 192Khz"
            "DelayBufferSize = 1600; // ${_mark}: 33 ms at 48 kHz")
        file(READ "${_source}" _text)
        octet_replace_range("std::rand() / (float)RAND_MAX" "std::rand() / (float)RAND_MAX"
            "Random() / (float)INT32_MAX")
    endif()
    octet_read("DSP/MultitapDelay.h")
    if(_found EQUAL -1)
        octet_replace_range("DelayBufferSize = 192000 * 2;" "DelayBufferSize = 192000 * 2;"
            "DelayBufferSize = 1; // ${_mark}: the preset does not use these taps")
        file(READ "${_source}" _text)
        octet_replace_range("std::vector<float> seedValues;" "std::vector<float> seedValues;"
            "std::array<float, MaxTaps * 3> seedValues;")
        file(READ "${_source}" _text)
        octet_replace_range("Generate(seed, MaxTaps * 3, crossSeed)" "Generate(seed, MaxTaps * 3, crossSeed)"
            "Generate<MaxTaps * 3>(seed, crossSeed)")
    endif()
    octet_read("DSP/AllpassDiffuser.h")
    if(_found EQUAL -1)
        octet_replace_range("std::vector<float> seedValues;" "std::vector<float> seedValues;"
            "std::array<float, MaxStageCount * 3> seedValues; // ${_mark}")
        file(READ "${_source}" _text)
        octet_replace_range("Generate(seed, MaxStageCount * 3" "Generate(seed, MaxStageCount * 3, crossSeed)"
            "Generate<MaxStageCount * 3>(seed, crossSeed)")
    endif()
    octet_read("DSP/DelayLine.h")
    if(_found EQUAL -1)
        set(_old "\t\t\t\tlowPass.Process(tempBuffer, tempBuffer, bufSize);\n")
        octet_replace_range("${_old}" "${_old}"
"${_old}\t\t\telse
\t\t\t\tlowPass.Output = tempBuffer[bufSize - 1]; // ${_mark}
")
    endif()
    octet_read("DSP/ReverbChannel.h")
    if(_found EQUAL -1)
        octet_replace_range("Generate(delayLineSeed, TotalLineCount * 3, crossSeed);"
            "Generate(delayLineSeed, TotalLineCount * 3, crossSeed);"
            "Generate<TotalLineCount * 3>(delayLineSeed, crossSeed); // ${_mark}")
    endif()
    octet_read("DSP/RandomBuffer.h")
    if(_found EQUAL -1)
        octet_replace_range("#include <vector>\n" "\t};\n}\n"
"#include <array>
#include <climits>
#include <stdint.h>
#include \"LcgRandom.h\"

namespace Cloudseed
{
	// ${_mark}: the calculation of RandomBuffer.cpp, with arrays.
	class RandomBuffer
	{
	public:
		template<int count>
		static std::array<float, count> Generate(uint64_t seed, float crossSeed)
		{
			LcgRandom randomA(seed);
			LcgRandom randomB(~seed);
			std::array<float, count> output;
			for (float& value : output)
			{
				float a = randomA.NextUInt() / (float)UINT_MAX;
				float b = randomB.NextUInt() / (float)UINT_MAX;
				value = a * (1 - crossSeed) + b * crossSeed;
			}
			return output;
		}
	};
}
")
    endif()
    octet_read("Parameters.h")
    if(_found EQUAL -1)
        octet_replace_range("    inline void FormatParameter(" "\n    }\n}"
            "    // ${_mark}: FormatParameter is not in Octet.\n}")
    endif()
    octet_read("Programs.h")
    if(_found EQUAL -1)
        octet_replace_range("\tfloat ProgramDarkPlate[" "\tfloat ProgramDarkPlate["
            "\t// ${_mark}\n\tinline float ProgramDarkPlate[")
        file(READ "${_source}" _text)
        octet_replace_range("\tvoid initPrograms()" "\tvoid initPrograms()" "\tinline void initPrograms()")
    endif()
else()
    message(FATAL_ERROR "Octet: PART must be eurorack, stmlib or cloudseed.")
endif()
