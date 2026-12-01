cmake_minimum_required(VERSION 3.22)

project(MakingMusicScanSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Universal binary on macOS (Apple Silicon + Intel). Override with -DCMAKE_OSX_ARCHITECTURES=arm64 for a faster build.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

# JUCE is downloaded at configure time. To use a local copy instead:
#   cmake -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.6
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

# Set -DMM_BUILD_HOST=ON to also build JUCE's AudioPluginHost for testing.
option(MM_BUILD_HOST "Build JUCE AudioPluginHost" OFF)
if(MM_BUILD_HOST)
    add_subdirectory(${juce_SOURCE_DIR}/extras/AudioPluginHost ${CMAKE_BINARY_DIR}/AudioPluginHost)
endif()

set(MM_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND MM_FORMATS AU)
endif()

juce_add_plugin(MakingMusicScanSynth
    COMPANY_NAME "Makingmusic"
    PLUGIN_MANUFACTURER_CODE Mkmu
    PLUGIN_CODE Scn1
    PRODUCT_NAME "Makingmusic Scan Synth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    FORMATS ${MM_FORMATS})

target_sources(MakingMusicScanSynth PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(MakingMusicScanSynth PRIVATE Source)

target_compile_definitions(MakingMusicScanSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MakingMusicScanSynth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline smoke test that renders every preset to WAV: -DMM_BUILD_TESTS=ON
option(MM_BUILD_TESTS "Build the offline render test" OFF)
if(MM_BUILD_TESTS)
    juce_add_console_app(ScanSynthRenderTest PRODUCT_NAME "ScanSynthRenderTest")
    target_sources(ScanSynthRenderTest PRIVATE tools/RenderTest.cpp)
    target_include_directories(ScanSynthRenderTest PRIVATE Source)
    target_compile_definitions(ScanSynthRenderTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ScanSynthRenderTest PRIVATE MakingMusicScanSynth juce::juce_audio_formats)
endif()
