# JUCE keeps the channel pointers of an AudioBuffer in the object only for fewer than 32 channels. Octet has 17
# stereo outputs, which is 34 channels, so the plug-in wrappers would allocate memory in each audio block (H7).
# This script makes the space larger. You can run it more than once.
#
#     cmake -DJUCE_DIR=<folder of JUCE> -P PatchJuce.cmake
set(_header "${JUCE_DIR}/modules/juce_audio_basics/buffers/juce_AudioSampleBuffer.h")
file(READ "${_header}" _text)
if(NOT _text MATCHES "preallocatedChannelSpace\\[40\\]")
    if(NOT _text MATCHES "preallocatedChannelSpace\\[32\\]")
        message(FATAL_ERROR "Octet: PatchJuce.cmake does not fit this version of JUCE.")
    endif()
    string(REPLACE "preallocatedChannelSpace[32]" "preallocatedChannelSpace[40]" _text "${_text}")
    file(WRITE "${_header}" "${_text}")
endif()
