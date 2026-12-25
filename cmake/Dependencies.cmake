# Third-party sources, pinned to commits. To use a local copy, set
# FETCHCONTENT_SOURCE_DIR_<NAME>, for example -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE.
include(FetchContent)

# nlohmann/json 3.12.0 (MIT)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 55f93686c01528224f448c19128836e7df245f72
    SYSTEM)
FetchContent_MakeAvailable(json)

if(OCTET_BUILD_TESTS)
    # Catch2 3.16.1 (BSL-1.0)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG 08092139210881f01a34e60c5f2fd6afa0ea4024
        SYSTEM)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()

if(OCTET_BUILD_APP)
    # JUCE 9.0.7 (used under AGPLv3)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a
        PATCH_COMMAND ${CMAKE_COMMAND} -DJUCE_DIR=<SOURCE_DIR> -P "${CMAKE_CURRENT_LIST_DIR}/PatchJuce.cmake"
        SYSTEM)
    FetchContent_MakeAvailable(JUCE)
    file(STRINGS "${juce_SOURCE_DIR}/modules/juce_audio_basics/buffers/juce_AudioSampleBuffer.h" _patched
        REGEX "preallocatedChannelSpace\\[40\\]")
    if(NOT _patched)
        message(WARNING "Octet: this copy of JUCE does not have the patch, so the plugin allocates memory on the "
                        "audio thread if a host uses all outputs. Run cmake/PatchJuce.cmake on the copy.")
    endif()
endif()
