# Measures the audio clip of a prompt (F5). No JUCE and no other library.
file(GLOB OCTET_ANALYSIS_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(octet_analysis STATIC ${OCTET_ANALYSIS_SOURCES})
add_library(octet::analysis ALIAS octet_analysis)
target_include_directories(octet_analysis PUBLIC include PRIVATE src)
target_link_libraries(octet_analysis PUBLIC octet::core PRIVATE octet::options)
