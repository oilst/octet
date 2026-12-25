# Four corrections of the pinned Csound sources. You can run this script more than once.
#
# 1. csoundPerformKsmps locks the API mutex of the instance for each frame of 32 samples. H7 forbids locks on the
#    audio thread. In Octet only one thread at a time uses an instance, so the lock protects nothing. The option
#    "realtime" of Csound also removes the lock, but then notes start on a different thread. The script removes
#    the lock from csoundPerformKsmps. All other functions keep it.
# 2. The opcode seed does not set the random numbers of pluck, rnd and birnd. Then two passes of the same notes are
#    not equal (H3). The script adds the start values from Top/csound.c to seed.
# 3. grain3 with the seed 0 takes its seed from a counter that seed does not set. This has the same effect. The
#    script takes the seed from the random numbers that seed sets.
# 4. diff, integ and samphold with an audio output accept a control value, but they read a full audio vector. They
#    then read the memory behind the value. The script changes the argument types, so the code does not compile.
#
#     cmake -DCSOUND_DIR=<folder of the Csound sources> -P PatchCsound.cmake
#
# The text "octet-csound-patch-1" in the library shows that the library has the patch. Csound.cmake looks for it.
# Increase the number here and in Csound.cmake when you change this script.

# Reads a source file into _text. _is_patched is true if the file contains the mark.
macro(octet_read file mark)
    set(_source "${CSOUND_DIR}/${file}")
    if(NOT EXISTS "${_source}")
        message(FATAL_ERROR "Octet: PatchCsound.cmake does not find ${_source}. Set CSOUND_DIR.")
    endif()
    file(READ "${_source}" _text)
    string(FIND "${_text}" "${mark}" _found)
    set(_is_patched TRUE)
    if(_found EQUAL -1)
        set(_is_patched FALSE)
    endif()
endmacro()

# Replaces a text that must occur exactly one time in _text.
function(octet_replace_once old new)
    string(FIND "${_text}" "${old}" first)
    string(FIND "${_text}" "${old}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "Octet: PatchCsound.cmake does not fit this version of Csound. "
                            "This file is not changed: ${_source}")
    endif()
    string(REPLACE "${old}" "${new}" changed "${_text}")
    set(_text "${changed}" PARENT_SCOPE)
endfunction()

set(_mark "Octet: the random numbers of pluck, rnd and birnd")
octet_read("OOps/cmath.c" "${_mark}")
if(NOT _is_patched)
    set(_seed "    csound->randSeed1 = seedVal == 0 ? 1 : (int32_t)seedVal;\n")
    string(CONCAT _start_values "    /* ${_mark} */\n"
        "    csound->ugens4_rand_16 = 1000;\n"
        "    csound->ugens4_rand_15 = 1000;\n"
        "    csound->rndfrac = 0.5;\n")
    octet_replace_once("${_seed}" "${_seed}${_start_values}")
    file(WRITE "${_source}" "${_text}")
endif()

set(_mark "Octet: the seed of grain3")
octet_read("Opcodes/oscbnk.c" "${_mark}")
if(NOT _is_patched)
    string(CONCAT _counter "    if (pp->oscbnk_seed > 0UL)\n"
        "      pp->oscbnk_seed += 23UL;\n"
        "    else\n"
        "      pp->oscbnk_seed = (uint32) csound->GetRandomSeedFromTime();\n")
    octet_replace_once("${_counter}" "    /* ${_mark} comes from the numbers that the opcode seed sets. */
    pp->oscbnk_seed = (uint32) csound->Rand31(csound->RandSeed31(csound));\n")
    file(WRITE "${_source}" "${_text}")
endif()

set(_mark "Octet: audio input for diff, integ and samphold")
octet_read("Engine/entry.c" "${_mark}")
if(NOT _is_patched)
    set(_diff "  { \"diff\",   S(INDIFF),0,    \"a\", ")
    octet_replace_once("${_diff}\"xo\"" "  /* ${_mark} */\n${_diff}\"ao\"")
    set(_integ "  { \"integ\", S(INDIFF),  0,   \"a\", ")
    octet_replace_once("${_integ}\"xo\"" "${_integ}\"ao\"")
    set(_samphold "  { \"samphold\",S(SAMPHOLD),0, \"a\", ")
    octet_replace_once("${_samphold}\"xxoo\"" "${_samphold}\"axoo\"")
    file(WRITE "${_source}" "${_text}")
endif()

set(_mark "octet-csound-patch-1")
octet_read("Top/csound_perf.c" "${_mark}")
if(NOT _is_patched)
    set(_condition "if (!csound->oparms->realtime) // no API lock in realtime mode\n")
    set(_begin "  do {\n    done = sense_events(csound);\n")
    octet_replace_once("  ${_condition}    csoundLockMutex(csound->API_lock);\n${_begin}"
        "  /* Octet: no API lock, because one thread owns the instance. */\n${_begin}")
    set(_done "    if (UNLIKELY(done)) {\n")
    octet_replace_once("${_done}      ${_condition}        csoundUnlockMutex(csound->API_lock);\n" "${_done}")
    set(_end "  } while (perform_control_period(csound));\n")
    octet_replace_once("${_end}  ${_condition}    csoundUnlockMutex(csound->API_lock);\n" "${_end}")
    string(APPEND _text "\nconst char octet_csound_patch[] = \"${_mark}\";\n")
    file(WRITE "${_source}" "${_text}")
endif()
