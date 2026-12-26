# The companion app (M2). It starts the agent tool of the user, because a plugin must not start a process.
juce_add_gui_app(OctetCompanion
    PRODUCT_NAME "GrooveLM Companion"
    DESCRIPTION "Connects GrooveLM to the AI tool on this computer"
    COMPANY_NAME "Comerge"
    BUNDLE_ID ch.groovelm.companion
    ICON_BIG "${PROJECT_SOURCE_DIR}/app/assets/icon.png"
    ICON_SMALL "${PROJECT_SOURCE_DIR}/app/assets/icon-small.png"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    # The app starts without an icon in the Dock. It shows the icon while its window is open.
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/></dict></plist>")

target_sources(OctetCompanion PRIVATE
    src/CompanionApp.cpp
    src/CompanionHost.cpp
    src/CompanionText.cpp
    src/CompanionView.cpp
    src/ObservedTool.cpp
    src/SelfTest.cpp
    # The look of the plugin. This file needs only JUCE and Theme.h.
    ${PROJECT_SOURCE_DIR}/app/src/ui/OctetLookAndFeel.cpp)
# The private headers of the agent library start a process that cannot hang. The app asks for the version of the tool.
target_include_directories(OctetCompanion PRIVATE
    src
    ${PROJECT_SOURCE_DIR}/app/src
    ${PROJECT_SOURCE_DIR}/providers/agent/src)
target_compile_features(OctetCompanion PRIVATE cxx_std_20)
target_compile_definitions(OctetCompanion PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:OctetCompanion,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:OctetCompanion,JUCE_VERSION>")
target_link_libraries(OctetCompanion PRIVATE
    octet::options
    octet::agent
    octet::core
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)

if(APPLE)
    target_sources(OctetCompanion PRIVATE src/menu_bar_name.mm src/StopSignals.cpp)
    # The linker signs the binary, but not the bundle.
    add_custom_command(TARGET OctetCompanion POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:OctetCompanion>"
        VERBATIM)
endif()

if(OCTET_BUILD_TESTS)
    # The code without an interface.
    add_executable(octet_companion_tests
        tests/CompanionHostTests.cpp
        src/CompanionHost.cpp
        src/CompanionText.cpp
        src/ObservedTool.cpp)
    target_include_directories(octet_companion_tests PRIVATE src ${PROJECT_SOURCE_DIR}/providers/agent/src)
    target_link_libraries(octet_companion_tests PRIVATE
        octet::options octet::agent octet::core Catch2::Catch2WithMain)
    include(Catch)
    catch_discover_tests(octet_companion_tests TEST_PREFIX "companion: " DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 60)

    # A fake tool and a socket in a new folder. The test opens no window.
    add_test(NAME "companion: The app serves the state of a tool"
        COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/self_test.sh" "$<TARGET_FILE:OctetCompanion>")
    set_tests_properties("companion: The app serves the state of a tool" PROPERTIES TIMEOUT 60)
endif()
