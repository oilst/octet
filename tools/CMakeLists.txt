# The integration tests use this library also.
add_library(octet_offline STATIC OfflineRenderer.cpp WavFile.cpp)
add_library(octet::offline ALIAS octet_offline)
target_include_directories(octet_offline PUBLIC .)
target_link_libraries(octet_offline PUBLIC octet::core PRIVATE octet::options)

add_executable(octet_render octet_render.cpp)
target_link_libraries(octet_render PRIVATE octet::offline octet::csound_backend octet::options)
