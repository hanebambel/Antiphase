cmake_minimum_required(VERSION 3.22)
# Before project(): set any later it is ignored, and the plugins load only on the macOS they were built on.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")
project(Antiphase VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(COPY_PLUGINS "Copy the built plugins into ~/Library/Audio/Plug-Ins" ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.7
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
# A built plugin's matching source is this repository plus JUCE at this commit, which is what the tag names.
# A shallow clone cannot ask for a commit, so ask for the tag and check what came.
set(JUCE_COMMIT ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a)
execute_process(COMMAND git -C ${juce_SOURCE_DIR} rev-parse HEAD OUTPUT_VARIABLE JUCE_GOT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(JUCE_GOT AND NOT JUCE_GOT STREQUAL JUCE_COMMIT)
    message(FATAL_ERROR "JUCE 9.0.7 is expected at commit ${JUCE_COMMIT}; this checkout is at ${JUCE_GOT}")
endif()

juce_add_plugin(Antiphase
    COMPANY_NAME "Antiphase"
    BUNDLE_ID com.antiphase.antiphase
    PLUGIN_MANUFACTURER_CODE Anph
    PLUGIN_CODE Antp
    PRODUCT_NAME "Antiphase"
    FORMATS AU VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Filter Modulation
    COPY_PLUGIN_AFTER_BUILD ${COPY_PLUGINS})

target_sources(Antiphase PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Effects.cpp Source/EffectsPanel.cpp)

target_compile_definitions(Antiphase PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Antiphase
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The instrument: the same circuits behind a keyboard.
juce_add_plugin(AntiphaseSynth
    COMPANY_NAME "Antiphase"
    BUNDLE_ID com.antiphase.antiphase-synth
    PLUGIN_MANUFACTURER_CODE Anph
    PLUGIN_CODE Asyn
    PRODUCT_NAME "Antiphase Synth"
    FORMATS AU VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD ${COPY_PLUGINS})

target_sources(AntiphaseSynth PRIVATE Source/SynthProcessor.cpp Source/SynthEditor.cpp Source/PresetBank.cpp)

target_compile_definitions(AntiphaseSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(AntiphaseSynth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# One self-check: every circuit block against its reference figures, then the real processor rendered offline.
add_executable(Tests Tests/Tests.cpp)
target_include_directories(Tests PRIVATE $<TARGET_PROPERTY:Antiphase,INCLUDE_DIRECTORIES>)
target_compile_definitions(Tests PRIVATE $<TARGET_PROPERTY:Antiphase,COMPILE_DEFINITIONS> ANTIPHASE_SPICE_REF="${CMAKE_SOURCE_DIR}/spice/ref")
target_link_libraries(Tests PRIVATE Antiphase)
# The instrument's: its engine alone, then the plugin as a host sees it.
add_executable(SynthTests Tests/SynthTests.cpp)
target_compile_definitions(SynthTests PRIVATE ANTIPHASE_SPICE_REF="${CMAKE_SOURCE_DIR}/spice/ref")
add_executable(SynthPluginTests Tests/SynthPluginTests.cpp)
target_include_directories(SynthPluginTests PRIVATE $<TARGET_PROPERTY:AntiphaseSynth,INCLUDE_DIRECTORIES>)
target_compile_definitions(SynthPluginTests PRIVATE $<TARGET_PROPERTY:AntiphaseSynth,COMPILE_DEFINITIONS>)
target_link_libraries(SynthPluginTests PRIVATE AntiphaseSynth)
# The circuits' arithmetic may be reordered, and divisions by constants turned into multiplications: a sixth less
# work. Not -ffast-math, which would also take the checks for what is not a number out.
set_source_files_properties(Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Effects.cpp Source/EffectsPanel.cpp Source/SynthProcessor.cpp
    Tests/Tests.cpp Tests/SynthTests.cpp Tests/SynthPluginTests.cpp PROPERTIES COMPILE_OPTIONS
    "-freciprocal-math;-fassociative-math;-fno-signed-zeros;-fno-trapping-math;-ffp-contract=fast")

enable_testing()
add_test(NAME Tests COMMAND Tests)
add_test(NAME SynthTests COMMAND SynthTests)
add_test(NAME SynthPluginTests COMMAND SynthPluginTests)

include(Private.cmake OPTIONAL)
