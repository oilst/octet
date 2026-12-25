include(Catch)
# Code with sanitizers is more than ten times slower.
if(OCTET_SANITIZE)
    set(OCTET_TEST_TIMEOUT 600)
else()
    set(OCTET_TEST_TIMEOUT 60)
endif()
function(octet_add_test name)
    file(GLOB sources CONFIGURE_DEPENDS ${name}/*.cpp)
    if(NOT sources)
        return()
    endif()
    add_executable(octet_${name}_tests ${sources})
    target_include_directories(octet_${name}_tests PRIVATE support)
    target_link_libraries(octet_${name}_tests PRIVATE ${ARGN} octet::options nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    catch_discover_tests(octet_${name}_tests TEST_PREFIX "${name}: " PROPERTIES TIMEOUT ${OCTET_TEST_TIMEOUT})
endfunction()

octet_add_test(core octet::core)
octet_add_test(csound octet::csound_backend octet::core)
if(TARGET octet_offline)
    octet_add_test(integration octet::offline octet::csound_backend octet::core)
    target_compile_definitions(octet_integration_tests PRIVATE OCTET_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

    # The commands of octet_render that the quality test uses. See quality/README.md.
    set(part "${CMAKE_CURRENT_SOURCE_DIR}/integration/part.json")
    add_test(NAME "tools: Check a part" COMMAND octet_render --check "${part}" --tempo 90)
    add_test(NAME "tools: Render a part" COMMAND octet_render --part "${part}" --tempo 90 -o part.wav)
    set_tests_properties("tools: Render a part" PROPERTIES
        PASS_REGULAR_EXPRESSION "4 bars, 10.67 s of audio" FAIL_REGULAR_EXPRESSION "silent")
    add_test(NAME "tools: Print the reference text" COMMAND octet_render --reference)
    set_tests_properties("tools: Print the reference text" PROPERTIES
        PASS_REGULAR_EXPRESSION "RULES FOR THE CODE.*OPCODES.*TESTED EXAMPLES")
endif()
