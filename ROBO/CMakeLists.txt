cmake_minimum_required(VERSION 3.22)
project(ROBO VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static C runtime on Windows so the plugin needs no extra DLLs / redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)

# The VST3 manifest helper can't run when cross-compiling (Linux -> Windows).
if(CMAKE_CROSSCOMPILING)
    set(ROBO_AUTO_MANIFEST FALSE)
else()
    set(ROBO_AUTO_MANIFEST TRUE)
endif()

# DSP test (no JUCE needed):  cmake -B build-test -DROBO_TESTS_ONLY=ON && cmake --build build-test && ./build-test/robo_dsp_test
option(ROBO_TESTS_ONLY "Only build the offline DSP test" OFF)

enable_testing()
add_executable(robo_dsp_test tests/dsp_test.cpp)
add_test(NAME dsp COMMAND robo_dsp_test)

if(ROBO_TESTS_ONLY)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(ROBO
    COMPANY_NAME "ROBO Audio"
    BUNDLE_ID com.roboaudio.robo
    PLUGIN_MANUFACTURER_CODE Robo
    PLUGIN_CODE Rbo1
    FORMATS VST3 Standalone
    PRODUCT_NAME "ROBO"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_AUTO_MANIFEST ${ROBO_AUTO_MANIFEST}
    VST3_CATEGORIES Fx "Pitch Shift")

target_sources(ROBO PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(ROBO PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(MINGW)
    target_link_options(ROBO PRIVATE -static -static-libgcc -static-libstdc++)
endif()

target_link_libraries(ROBO
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_lto_flags
           juce::juce_recommended_warning_flags)

# Optional: render the editor to a PNG for visual checks (needs xvfb-run on Linux).
option(ROBO_SNAPSHOT "Build the UI snapshot tool" OFF)
if(ROBO_SNAPSHOT)
    juce_add_console_app(ROBO_Snapshot PRODUCT_NAME "ROBO Snapshot")
    target_sources(ROBO_Snapshot PRIVATE tests/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(ROBO_Snapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(ROBO_Snapshot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
