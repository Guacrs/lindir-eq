cmake_minimum_required(VERSION 3.22)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(LindirEQ
    VERSION 0.9.0
    DESCRIPTION "Lindir EQ"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# JUCE 7 is dual-licensed GPL-3.0 / commercial. JUCE 8 and later are AGPL-3.0.
# This personal-use project stays on the GPL line.
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 7.0.14-security
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.9.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)

add_library(LindirEQCore STATIC
    Source/DSP/OutputGain.cpp
    Source/DSP/CharacterStage.cpp
    Source/DSP/AutoGain.cpp
    Source/DSP/DynamicGain.cpp
    Source/DSP/NaturalPhase.cpp
    Source/DSP/LinearPhase.cpp
    Source/DSP/SpectralDynamics.cpp
    Source/DSP/EqMatch.cpp
    Source/DSP/EqBank.cpp
    Source/DSP/SpectrumTap.cpp
    Source/State/PluginState.cpp
    Source/State/ParameterHistory.cpp
    Source/State/StateSnapshot.cpp
    Source/State/CompareSlots.cpp
    Source/State/PresetLibrary.cpp
    Source/State/ActiveBandLink.cpp
    Source/State/MatchSession.cpp
    Source/State/InstanceRegistry.cpp
    Source/PluginProcessor.cpp
    Source/UI/PluginEditor.cpp
    Source/UI/EqDisplay.cpp
    Source/UI/BandPanel.cpp
    Source/UI/MatchPanel.cpp)

target_include_directories(LindirEQCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")

target_compile_definitions(LindirEQCore
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=1)

target_link_libraries(LindirEQCore
    PUBLIC
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
    PRIVATE
        juce::juce_recommended_warning_flags)

set_target_properties(LindirEQCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Audio Unit only. VST3, AAX, and standalone are intentionally not built.
if(APPLE)
    juce_add_plugin(LindirEQ
        COMPANY_NAME "Guacrs"
        COMPANY_COPYRIGHT "Copyright (c) 2026 Guacrs"
        BUNDLE_ID com.guacrs.lindireq
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
        PLUGIN_MANUFACTURER_CODE Guac
        PLUGIN_CODE Lndr
        FORMATS AU
        PRODUCT_NAME "Lindir EQ"
        PLUGIN_NAME "Lindir EQ"
        AU_MAIN_TYPE kAudioUnitType_Effect
        AU_EXPORT_PREFIX LindirEQ
        DESCRIPTION "Lindir EQ")

    target_sources(LindirEQ PRIVATE Source/PluginEntry.cpp)

    target_compile_definitions(LindirEQ
        PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_DISPLAY_SPLASH_SCREEN=1)

    target_link_libraries(LindirEQ
        PUBLIC
            LindirEQCore
            juce::juce_recommended_config_flags
        PRIVATE
            juce::juce_recommended_warning_flags)

    # Hosts the built Audio Unit and writes the CI preview WAVs.
    # Presets are a JSON list so later stages can add EQ curves without a workflow change.
    juce_add_console_app(LindirPreview
        PRODUCT_NAME "LindirPreview"
        COMPANY_NAME "Guacrs"
        BUNDLE_ID com.guacrs.lindireq.preview
        PLUGIN_MANUFACTURER_CODE Guac
        PLUGIN_CODE Prev
        PLUGINHOST_AU TRUE
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE)

    target_sources(LindirPreview PRIVATE tools/PreviewRender.cpp)
    target_include_directories(LindirPreview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)

    target_compile_definitions(LindirPreview
        PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=1)

    target_link_libraries(LindirPreview
        PRIVATE
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
else()
    message(STATUS "Lindir EQ Audio Unit is built on macOS only. Configuring the unit tests.")
endif()

juce_add_console_app(LindirScreenshot
    PRODUCT_NAME "LindirScreenshot"
    COMPANY_NAME "Guacrs"
    BUNDLE_ID com.guacrs.lindireq.screenshot
    PLUGIN_MANUFACTURER_CODE Guac
    PLUGIN_CODE Shot
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(LindirScreenshot PRIVATE tools/RenderEditor.cpp)

target_compile_definitions(LindirScreenshot
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=1)

target_link_libraries(LindirScreenshot
    PRIVATE
        LindirEQCore
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

add_executable(LindirEQTests tests/PluginTests.cpp tests/EqTests.cpp tests/UiTests.cpp tests/ShapeTests.cpp tests/PlacementTests.cpp tests/DynamicTests.cpp tests/SidechainTests.cpp tests/PhaseTests.cpp tests/AutoGainTests.cpp tests/HistoryTests.cpp tests/CompareTests.cpp tests/PresetTests.cpp tests/ActiveBandTests.cpp tests/SwitchTests.cpp tests/HintTests.cpp tests/SpectralTests.cpp tests/MatchTests.cpp tests/CollisionTests.cpp tests/CharacterTests.cpp tests/SketchTests.cpp tests/InstanceTests.cpp tests/SurroundTests.cpp tests/ConvolutionTests.cpp)

target_link_libraries(LindirEQTests
    PRIVATE
        LindirEQCore
        Catch2::Catch2)

include(CTest)
include(Catch)
catch_discover_tests(LindirEQTests)
