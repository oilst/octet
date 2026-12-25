# The model providers (M1). They use only the headers of the core and have no JUCE, so the core tests cover them.
function(octet_add_provider name)
    file(GLOB sources CONFIGURE_DEPENDS ${name}/src/*.cpp)
    add_library(octet_${name} STATIC ${sources})
    add_library(octet::${name} ALIAS octet_${name})
    target_include_directories(octet_${name}
        PUBLIC ${name}/include ${PROJECT_SOURCE_DIR}/core/include
        PRIVATE ${name}/src)
    target_link_libraries(octet_${name} PRIVATE octet::options nlohmann_json::nlohmann_json)
endfunction()

# The common part of the providers with a model API.
octet_add_provider(http)
octet_add_provider(claude)
target_link_libraries(octet_claude PUBLIC octet::http)
octet_add_provider(openrouter)
target_link_libraries(octet_openrouter PUBLIC octet::http)
octet_add_provider(agent)

if(APPLE)
    # The keychain and the network of macOS.
    add_library(octet_macos STATIC macos/src/Keychain.mm macos/src/UrlSessionTransport.mm)
    add_library(octet::macos ALIAS octet_macos)
    target_include_directories(octet_macos PUBLIC macos/include)
    target_compile_options(octet_macos PRIVATE -fobjc-arc -Wno-unused-parameter)
    target_link_libraries(octet_macos PUBLIC octet::http PRIVATE octet::options "-framework Foundation" "-framework Security")
endif()
