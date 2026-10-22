cmake_minimum_required(VERSION 3.22)

project(M_BY_MIXEDBYANDREA VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
endif()

option(M_BUILD_TESTS "Build the offline DSP test program" OFF)
set(M_JUCE_PATH "" CACHE PATH "Use a local JUCE checkout instead of downloading it")

# ---- JUCE ------------------------------------------------------------------
if(M_JUCE_PATH)
    add_subdirectory(${M_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.12
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---- Plugin ----------------------------------------------------------------
# AU only builds on macOS and AAX on macOS/Windows; JUCE skips formats the
# current platform can't build. The AAX SDK ships inside JUCE 8.
juce_add_plugin(M_Plugin
    PRODUCT_NAME                "=M="
    COMPANY_NAME                "mixedbyandrea"
    BUNDLE_ID                   "com.mixedbyandrea.m"
    PLUGIN_MANUFACTURER_CODE    Mxba
    PLUGIN_CODE                 Mm6b
    DESCRIPTION                 "6-band enhance limiter by mixedbyandrea"
    FORMATS                     AU VST3 AAX Standalone
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Dynamics Mastering
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_CATEGORY                AAX_ePlugInCategory_Dynamics)

target_sources(M_Plugin PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(M_Plugin PRIVATE Source)

target_compile_definitions(M_Plugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(M_Plugin
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Tests -----------------------------------------------------------------
if(M_BUILD_TESTS)
    juce_add_console_app(M_Tests PRODUCT_NAME "M_Tests")
    target_sources(M_Tests PRIVATE Tests/DspTests.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(M_Tests PRIVATE Source)
    target_compile_definitions(M_Tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(M_Tests PRIVATE
        juce::juce_audio_utils juce::juce_dsp
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
