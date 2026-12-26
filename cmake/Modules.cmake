# Builds the sound modules (F8, F10) as a static library and defines octet::modules.
#
# The sources are the open source sound code of Plaits, Elements, Rings, Clouds, Beads and Warps by Emilie Gillet
# (MIT), and the reverb CloudSeed by Ghost Note Audio (MIT). The hardware interface and the tests of the first six are
# not in the library. Four effects of Airwindows by Chris Johnson (MIT) are in third_party/airwindows.
# docs/licenses/modules.txt has the licences.
#
# cmake/PatchModules.cmake makes the random numbers repeatable (H3) and removes data with unclear rights.
include(FetchContent)

set(_mod_patch "${CMAKE_CURRENT_LIST_DIR}/PatchModules.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_mod_patch}")
file(SHA256 "${_mod_patch}" _mod_patch_hash) # a change of the script starts the patch step again
# The sources include each other as "stmlib/...", so the folder must have this name.
FetchContent_Declare(stmlib
    GIT_REPOSITORY https://github.com/pichenettes/stmlib.git
    GIT_TAG d18def816c51d1da0c108236928b2bbd25c17481
    GIT_SUBMODULES ""
    SOURCE_DIR "${FETCHCONTENT_BASE_DIR}/modules/stmlib"
    PATCH_COMMAND ${CMAKE_COMMAND} -DPART=stmlib -DMODULES_DIR=<SOURCE_DIR> -DSCRIPT_HASH=${_mod_patch_hash}
        -P "${_mod_patch}")
FetchContent_Declare(eurorack
    GIT_REPOSITORY https://github.com/pichenettes/eurorack.git
    GIT_TAG f4cfa7697095a28d292bff758beb51deb49b5a86
    GIT_SUBMODULES ""
    PATCH_COMMAND ${CMAKE_COMMAND} -DPART=eurorack -DMODULES_DIR=<SOURCE_DIR> -DSCRIPT_HASH=${_mod_patch_hash}
        -P "${_mod_patch}")
# The folder has a name that Octet can include. "DSP/..." alone could be a file of a different library.
FetchContent_Declare(cloudseed
    GIT_REPOSITORY https://github.com/GhostNoteAudio/CloudSeedCore.git
    GIT_TAG deb21ded9eb7dad9b3ff94ce1ba96a963716594e
    SOURCE_DIR "${FETCHCONTENT_BASE_DIR}/modules/cloudseed"
    PATCH_COMMAND ${CMAKE_COMMAND} -DPART=cloudseed -DMODULES_DIR=<SOURCE_DIR> -DSCRIPT_HASH=${_mod_patch_hash}
        -P "${_mod_patch}")
FetchContent_MakeAvailable(stmlib eurorack cloudseed)
# FETCHCONTENT_SOURCE_DIR_<NAME> selects a local copy, and CMake then does not run the patch.
foreach(_mod_file "${stmlib_SOURCE_DIR}/utils/random.h" "${eurorack_SOURCE_DIR}/warps/dsp/modulator.cc"
        "${cloudseed_SOURCE_DIR}/DSP/Utils.h")
    file(READ "${_mod_file}" _mod_text)
    if(NOT _mod_text MATCHES "octet-modules-patch-5")
        message(WARNING "Octet: ${_mod_file} does not have the patch. Run cmake/PatchModules.cmake for this copy. "
                        "Without it, two passes of the same notes are not equal, and some modules have faults.")
    endif()
endforeach()

file(GLOB_RECURSE _mod_sources
    "${eurorack_SOURCE_DIR}/plaits/dsp/*.cc"
    "${eurorack_SOURCE_DIR}/elements/dsp/*.cc"
    "${eurorack_SOURCE_DIR}/rings/dsp/*.cc"
    "${eurorack_SOURCE_DIR}/clouds/dsp/*.cc"
    "${eurorack_SOURCE_DIR}/beads/dsp/*.cc"
    "${eurorack_SOURCE_DIR}/warps/dsp/*.cc")
# This class connects all engines with the hardware. It needs the FM patches.
list(REMOVE_ITEM _mod_sources "${eurorack_SOURCE_DIR}/plaits/dsp/voice.cc")
add_library(octet_modules STATIC ${_mod_sources}
    "${eurorack_SOURCE_DIR}/plaits/resources.cc"
    "${eurorack_SOURCE_DIR}/elements/resources.cc"
    "${eurorack_SOURCE_DIR}/rings/resources.cc"
    "${eurorack_SOURCE_DIR}/clouds/resources.cc"
    "${eurorack_SOURCE_DIR}/beads/resources.cc"
    "${eurorack_SOURCE_DIR}/warps/resources.cc"
    "${PROJECT_SOURCE_DIR}/third_party/airwindows/airwindows.cpp"
    "${cloudseed_SOURCE_DIR}/DSP/Biquad.cpp"
    "${stmlib_SOURCE_DIR}/dsp/atan.cc"
    "${stmlib_SOURCE_DIR}/dsp/units.cc")
add_library(octet::modules ALIAS octet_modules)
cmake_path(GET stmlib_SOURCE_DIR PARENT_PATH _mod_include)
cmake_path(GET cloudseed_SOURCE_DIR PARENT_PATH _mod_cloudseed_include)
target_include_directories(octet_modules SYSTEM PUBLIC "${_mod_include}" "${_mod_cloudseed_include}"
    "${eurorack_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/third_party/airwindows")
# TEST selects the C++ code in place of the assembler code for the processor of the hardware.
target_compile_definitions(octet_modules PUBLIC TEST)
target_compile_options(octet_modules PRIVATE -w)
if(OCTET_SANITIZE)
    # The modules calculate positions in their memory from the arguments, so the tests must see a wrong access.
    target_compile_options(octet_modules PRIVATE -fsanitize=address -O1)
endif()
