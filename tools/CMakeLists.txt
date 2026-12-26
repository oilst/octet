# The integration tests use this library also.
add_library(octet_offline STATIC ClipFile.cpp OfflineRenderer.cpp ProviderMeasurement.cpp)
add_library(octet::offline ALIAS octet_offline)
target_include_directories(octet_offline PUBLIC .)
target_link_libraries(octet_offline PUBLIC octet::core octet::http
    PRIVATE octet::analysis octet::options nlohmann_json::nlohmann_json)

add_executable(octet_render octet_render.cpp)
target_link_libraries(octet_render PRIVATE octet::offline octet::csound_backend octet::options)

# It measures the modules inside of the backend.
add_executable(octet_modules_map octet_modules_map.cpp)
target_link_libraries(octet_modules_map PRIVATE octet::csound_backend octet::options)
target_include_directories(octet_modules_map PRIVATE "${PROJECT_SOURCE_DIR}/backends/csound/src")

if(APPLE) # it needs the keychain and the network of macOS
    add_executable(octet_generate octet_generate.cpp)
    target_link_libraries(octet_generate PRIVATE
        octet::offline octet::csound_backend octet::claude octet::openrouter octet::agent octet::macos octet::options)
    if(OCTET_BUILD_TESTS)
        # Wrong use only, so these commands never connect to a provider.
        add_test(NAME "tools: The measurement never prints an unknown argument"
            COMMAND octet_generate --provider claude --key secret-text)
        set_tests_properties("tools: The measurement never prints an unknown argument" PROPERTIES
            PASS_REGULAR_EXPRESSION "Argument 3 is not known" FAIL_REGULAR_EXPRESSION "secret-text")
        add_test(NAME "tools: The measurement needs a provider" COMMAND octet_generate --limit 1)
        set_tests_properties("tools: The measurement needs a provider" PROPERTIES
            PASS_REGULAR_EXPRESSION "Give the provider")
        add_test(NAME "tools: The measurement has no key for an agent tool"
            COMMAND octet_generate --provider agent --prompts none.tsv --output none --key-from-stdin)
        set_tests_properties("tools: The measurement has no key for an agent tool" PROPERTIES
            PASS_REGULAR_EXPRESSION "only for --provider claude and --provider openrouter")
        # The numbers of the prompts are the names of the results, so the same file two times is wrong. The
        # program reads the prompts before it makes a provider.
        set(prompts "${PROJECT_SOURCE_DIR}/quality/prompts.tsv")
        add_test(NAME "tools: The measurement accepts more than one file"
            COMMAND octet_generate --provider agent --socket none --prompts "${prompts}" --prompts "${prompts}"
                --output none)
        set_tests_properties("tools: The measurement accepts more than one file" PROPERTIES
            PASS_REGULAR_EXPRESSION "The number 01 is in prompts.tsv and in prompts.tsv")
        # The program reads the clip before it makes a provider, and the prompts are never sent (F5).
        function(octet_add_wrong_audio name message)
            add_test(NAME "tools: ${name}" COMMAND octet_generate --provider agent --socket none
                --prompts "${prompts}" --output none ${ARGN})
            set_tests_properties("tools: ${name}" PROPERTIES PASS_REGULAR_EXPRESSION "${message}")
        endfunction()
        octet_add_wrong_audio("The mode of a clip needs a clip (F5)" "are only for a run with --audio"
            --audio-mode match)
        octet_add_wrong_audio("The upload of a clip needs a clip (F5)" "are only for a run with --audio"
            --send-audio)
        octet_add_wrong_audio("A clip has two modes (F5)" "--audio-mode needs match or imitate"
            --audio none.wav --audio-mode other)
        octet_add_wrong_audio("The measurement needs a clip that it can read (F5)" "Cannot read the clip none.wav"
            --audio none.wav --send-audio)
    endif()
endif()
