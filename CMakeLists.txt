# ReviChoir - formant-grain choir instrument (SPEC.md)
cmake_minimum_required(VERSION 3.22)
# Deployment target MUST be set before project() (standing rule).
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
project(ReviChoir VERSION 1.0.2)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(ReviChoir
    COMPANY_NAME "keiso"
    COMPANY_COPYRIGHT "Copyright (c) 2026 keiso"
    BUNDLE_ID "com.keiso.revichoir"
    PLUGIN_MANUFACTURER_CODE Keis
    PLUGIN_CODE RVCH
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "ReviChoir"
    DESCRIPTION "Formant-grain choir synthesizer with three classic singing-voice engines"
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)
juce_generate_juce_header(ReviChoir)
target_sources(ReviChoir PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
target_compile_definitions(ReviChoir PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(ReviChoir PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Headless DSP test harness (Linux local check). Build with
# -DREVICHOIR_BUILD_TESTS=ON and run the produced console app.
option(REVICHOIR_BUILD_TESTS "Build the DSP test harness" OFF)
if(REVICHOIR_BUILD_TESTS)
    juce_add_console_app(ReviChoirTest PRODUCT_NAME "ReviChoirTest" VERSION 1.0.2)
    juce_generate_juce_header(ReviChoirTest)
    target_sources(ReviChoirTest PRIVATE Test/TestMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
    target_compile_definitions(ReviChoirTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="ReviChoir" JucePlugin_Desc="Formant-grain choir synthesizer with three classic singing-voice engines" JucePlugin_Manufacturer="keiso" JucePlugin_ManufacturerCode=0x4b656973 JucePlugin_PluginCode=0x52564348 JucePlugin_VersionString="1.0.0")
    target_link_libraries(ReviChoirTest PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# UI capture tool (Linux local check): renders the editor without a
# window frame to ui-capture.png in the project folder. Build with
# -DREVICHOIR_BUILD_CAPTURE=ON, run the console app from the
# project folder, then LOOK at the PNG for overflow / overlap /
# clipped labels (standing rule, 2026-12-07).
option(REVICHOIR_BUILD_CAPTURE "Build the UI capture tool" OFF)
if(REVICHOIR_BUILD_CAPTURE)
    juce_add_console_app(ReviChoirCapture PRODUCT_NAME "ReviChoirCapture" VERSION 1.0.2)
    juce_generate_juce_header(ReviChoirCapture)
    target_sources(ReviChoirCapture PRIVATE Tools/CaptureMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
    target_compile_definitions(ReviChoirCapture PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="ReviChoir" JucePlugin_Desc="Formant-grain choir synthesizer with three classic singing-voice engines" JucePlugin_Manufacturer="keiso" JucePlugin_ManufacturerCode=0x4b656973 JucePlugin_PluginCode=0x52564348 JucePlugin_VersionString="1.0.0")
    target_link_libraries(ReviChoirCapture PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
