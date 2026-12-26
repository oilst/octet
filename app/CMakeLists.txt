# macOS shows this text if it asks the user for the access to one of these folders.
set(folder_text "<string>GrooveLM stores your recordings and opens your sessions and audio files in this folder.</string>")
set(folder_plist "")
foreach(folder DownloadsFolder DocumentsFolder DesktopFolder RemovableVolumes NetworkVolumes)
    string(APPEND folder_plist "<key>NS${folder}UsageDescription</key>${folder_text}")
endforeach()

# The logo, for the splash screen. The PNG files of the icon come from the SVG files. See assets/README.md.
juce_add_binary_data(octet_brand HEADER_NAME BrandData.h NAMESPACE BrandData SOURCES assets/mark.svg)
set_target_properties(octet_brand PROPERTIES POSITION_INDEPENDENT_CODE ON)

juce_add_plugin(Octet
    PRODUCT_NAME "GrooveLM"
    PLUGIN_NAME "GrooveLM"
    DESCRIPTION "AI instrument rack"
    COMPANY_NAME "Comerge"
    BUNDLE_ID ch.groovelm.rack
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon-small.png"
    PLUGIN_MANUFACTURER_CODE Grlm
    PLUGIN_CODE Grl1
    AU_EXPORT_PREFIX GrooveLMAU
    FORMATS VST3 AU Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    MICROPHONE_PERMISSION_ENABLED FALSE
    PLIST_TO_MERGE "<plist><dict>${folder_plist}</dict></plist>"
    COPY_PLUGIN_AFTER_BUILD ${OCTET_INSTALL_PLUGINS})

# The factory library is part of the program, so each installation has the same presets (F3).
file(GLOB OCTET_FACTORY_PRESETS CONFIGURE_DEPENDS factory/*.groovelmpreset)
juce_add_binary_data(OctetFactoryPresets
    HEADER_NAME FactoryPresetData.h
    NAMESPACE FactoryPresetData
    SOURCES ${OCTET_FACTORY_PRESETS})
set_target_properties(OctetFactoryPresets PROPERTIES POSITION_INDEPENDENT_CODE ON)

file(GLOB OCTET_PLUGIN_SOURCES CONFIGURE_DEPENDS
    src/audio/*.cpp src/model/*.cpp src/plugin/*.cpp src/ui/*.cpp)
target_sources(Octet PRIVATE ${OCTET_PLUGIN_SOURCES})
target_include_directories(Octet PUBLIC src)
target_compile_features(Octet PUBLIC cxx_std_20)

target_compile_definitions(Octet PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

target_link_libraries(Octet
    PRIVATE
        octet::options
        OctetFactoryPresets
        juce::juce_audio_utils
    PUBLIC
        octet::core
        octet::analysis
        octet::claude
        octet::openrouter
        octet::agent
        octet::macos
        octet::csound_backend
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# Only the standalone target has files, sessions and an audio device. The plug-in formats do not contain this code.
file(GLOB OCTET_STANDALONE_SOURCES CONFIGURE_DEPENDS src/standalone/*.cpp)
target_sources(Octet_Standalone PRIVATE ${OCTET_STANDALONE_SOURCES})
target_link_libraries(Octet_Standalone PRIVATE octet_brand)
# The server for the agent tool uses a private header of the agent library, as the companion app does.
target_include_directories(Octet_Standalone PRIVATE
    ${PROJECT_SOURCE_DIR}/companion/src
    ${PROJECT_SOURCE_DIR}/providers/agent/src)
if(APPLE)
    target_sources(Octet_Standalone PRIVATE ${PROJECT_SOURCE_DIR}/companion/src/StopSignals.cpp)
endif()

# Only the entry points of a plugin are visible. If not, macOS connects symbols of the plugin with those of a host or of
# a different plugin that also uses JUCE. The two then share objects, and the host can stop.
if(APPLE)
    target_link_options(Octet_VST3 PRIVATE
        "LINKER:-exported_symbol,_GetPluginFactory,-exported_symbol,_bundleEntry,-exported_symbol,_bundleExit")
    target_link_options(Octet_AU PRIVATE "LINKER:-exported_symbol,_GrooveLMAUFactory")
endif()

# JUCE signs only the VST3 bundle. The linker signs the binaries of the other two, but not their bundles.
foreach(format AU Standalone)
    get_target_property(bundle Octet_${format} JUCE_PLUGIN_ARTEFACT_FILE)
    add_custom_command(TARGET Octet_${format} POST_BUILD
        COMMAND codesign --force --sign - "${bundle}"
        VERBATIM)
endforeach()

# Links a console program with the code of the plugin shell.
function(octet_link_shell target)
    target_link_libraries(${target} PRIVATE Octet octet::options)
    target_include_directories(${target} SYSTEM PRIVATE $<TARGET_PROPERTY:Octet,INCLUDE_DIRECTORIES>)
    target_compile_definitions(${target} PRIVATE
        $<FILTER:$<TARGET_PROPERTY:Octet,COMPILE_DEFINITIONS>,EXCLUDE,JUCE_SHARED_CODE|JUCE_STANDALONE_APPLICATION>)
endfunction()

if(OCTET_BUILD_TOOLS)
    add_executable(octet_ui_snapshot tools/UiSnapshot.cpp src/standalone/Splash.cpp)
    octet_link_shell(octet_ui_snapshot)
    target_link_libraries(octet_ui_snapshot PRIVATE octet_brand)
    # The fake connection of the tests: a picture must never show the settings of the user.
    target_include_directories(octet_ui_snapshot PRIVATE tests ${PROJECT_SOURCE_DIR}/tests/support)
    target_compile_definitions(octet_ui_snapshot PRIVATE OCTET_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
endif()

if(OCTET_BUILD_TESTS)
    # The code of the shell in one program, without a window, a host or an audio device.
    add_executable(octet_app_tests
        tests/AgentServerTests.cpp
        tests/AudioFileTests.cpp
        tests/AudioPromptTests.cpp
        tests/AudioViewTests.cpp
        tests/BarCaptureTests.cpp
        tests/EditorTests.cpp
        tests/FactoryPresetTests.cpp
        tests/FileCallGate.cpp
        tests/FileReadHook.cpp
        tests/GenerateViewTests.cpp
        tests/HostPositionTests.cpp
        tests/InternalTransportTests.cpp
        tests/KnobPageTests.cpp
        tests/KnobTextTests.cpp
        tests/Main.cpp
        tests/ModelConnectionTests.cpp
        tests/ModelSetupTests.cpp
        tests/ParameterTests.cpp
        tests/PresetStoreTests.cpp
        tests/PresetViewTests.cpp
        tests/ProcessorTests.cpp
        tests/RecorderTests.cpp
        tests/SequencerTests.cpp
        tests/SessionDocumentTests.cpp
        tests/StepCopyTests.cpp
        tests/StepPageTests.cpp
        src/standalone/AgentServer.cpp
        src/standalone/BarCapture.cpp
        src/standalone/Recorder.cpp
        src/standalone/RecordingWriter.cpp
        src/standalone/SessionDocument.cpp
        ${PROJECT_SOURCE_DIR}/tests/csound/LockWatch.cpp)
    octet_link_shell(octet_app_tests)
    target_include_directories(octet_app_tests PRIVATE
        src
        ${PROJECT_SOURCE_DIR}/providers/agent/src
        ${PROJECT_SOURCE_DIR}/tests/csound
        ${PROJECT_SOURCE_DIR}/tests/support)
    target_compile_definitions(octet_app_tests PRIVATE OCTET_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_link_libraries(octet_app_tests PRIVATE Catch2::Catch2 nlohmann_json::nlohmann_json)
    include(Catch)
    catch_discover_tests(octet_app_tests TEST_PREFIX "app: " DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 180)

    # A host program that loads the built VST3 bundle. It has its own engine, to compare the sound.
    add_executable(octet_vst3_tests tests/Vst3HostTests.cpp)
    get_target_property(OCTET_VST3_BUNDLE Octet_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    add_dependencies(octet_vst3_tests Octet_VST3)
    target_include_directories(octet_vst3_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_compile_definitions(octet_vst3_tests PRIVATE
        OCTET_VST3_PATH="${OCTET_VST3_BUNDLE}"
        JUCE_PLUGINHOST_VST3=1
        JUCE_STANDALONE_APPLICATION=1
        JUCE_USE_CURL=0)
    target_link_libraries(octet_vst3_tests PRIVATE
        juce::juce_audio_processors_headless
        octet::csound_backend
        octet::options
        Catch2::Catch2)
    catch_discover_tests(octet_vst3_tests TEST_PREFIX "vst3: " DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 60)

    get_target_property(OCTET_AU_BUNDLE Octet_AU JUCE_PLUGIN_ARTEFACT_FILE)
    add_executable(octet_au_tests tests/AudioUnitTests.cpp)
    add_dependencies(octet_au_tests Octet_AU)
    target_compile_definitions(octet_au_tests PRIVATE OCTET_AU_PATH="${OCTET_AU_BUNDLE}")
    target_include_directories(octet_au_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_link_libraries(octet_au_tests PRIVATE octet::options Catch2::Catch2WithMain
        "-framework AudioToolbox" "-framework CoreFoundation")
    catch_discover_tests(octet_au_tests TEST_PREFIX "au: " DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 60)
endif()
