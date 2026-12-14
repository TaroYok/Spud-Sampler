cmake_minimum_required(VERSION 3.22)
project(SpudSampler VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")
# Static MSVC runtime: the plugin works on PCs without the Visual C++ redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if (MSVC)
    add_compile_options(/bigobj)   # Signalsmith's templates need it
endif()

# JUCE: a local checkout if JUCE_DIR is given (the laptop reuses Potato EQ's), otherwise the pinned commit.
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout")
if (JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce   # JUCE 9.0.5, same commit as Potato EQ
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG d60b7a78030661574a615b586d9325ba7a7fa7dd
        GIT_SHALLOW FALSE)
    FetchContent_MakeAvailable(juce)
endif()

option(SPUD_HEADLESS_LINUX "Build with minimal Linux system deps (containers)" OFF)
option(SPUD_BUILD_HARNESS "Build the end-to-end harness (checks + screenshot)" OFF)

set(SPUD_FORMATS VST3 Standalone)
if (APPLE)
    list(APPEND SPUD_FORMATS AU)
endif()

juce_add_plugin(SpudSampler
    COMPANY_NAME "Taroy Audio"
    BUNDLE_ID "com.taroyaudio.spudsampler"
    PLUGIN_MANUFACTURER_CODE Tary
    PLUGIN_CODE Spd1
    FORMATS ${SPUD_FORMATS}
    PRODUCT_NAME "Spud Sampler"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

# Inter (SIL Open Font License, Resources/Fonts/OFL-Inter.txt)
juce_add_binary_data(SpudFonts SOURCES Resources/Fonts/Inter-Regular.ttf Resources/Fonts/Inter-Bold.ttf)
# Potato EQ's pre-rendered glass panel, reflections, knob face and theme thumbnails
file(GLOB SPUD_ART CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Art/*)
juce_add_binary_data(SpudArt NAMESPACE ArtData HEADER_NAME ArtData.h SOURCES ${SPUD_ART})
set_target_properties(SpudFonts SpudArt PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Analysis and rendering: plain C++ shared by the plugin and the tests
add_library(spud_dsp STATIC Source/dsp/Analysis.cpp)
target_include_directories(spud_dsp PUBLIC Source third_party/signalsmith-stretch/include third_party/signalsmith-linear/include)
target_compile_features(spud_dsp PUBLIC cxx_std_20)
set_target_properties(spud_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(SPUD_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ui/Neon.cpp)
set(SPUD_DEFINES JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_WINDOWS_MEDIA_FORMAT=1)
set(SPUD_HEADLESS_DEFINES JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0 JUCE_USE_XRENDER=0
    JUCE_USE_XSHM=0 JUCE_ALSA=0 JUCE_JACK=0)

target_sources(SpudSampler PRIVATE ${SPUD_SOURCES})
target_compile_definitions(SpudSampler PUBLIC ${SPUD_DEFINES})
if (SPUD_HEADLESS_LINUX)
    target_compile_definitions(SpudSampler PUBLIC ${SPUD_HEADLESS_DEFINES})
endif()
target_link_libraries(SpudSampler
    PRIVATE spud_dsp SpudFonts SpudArt juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Exploit-mitigation flags for the shipped binaries
foreach (t SpudSampler SpudSampler_VST3 SpudSampler_AU SpudSampler_Standalone)
    if (TARGET ${t})
        if (MSVC)
            target_compile_options(${t} PRIVATE /guard:cf)
            target_link_options(${t} PRIVATE /guard:cf /DYNAMICBASE /NXCOMPAT)
        else()
            target_compile_options(${t} PRIVATE -fstack-protector-strong $<$<CONFIG:Release>:-D_FORTIFY_SOURCE=2>)
        endif()
    endif()
endforeach()

add_executable(spud_tests tests/DspTests.cpp)
target_link_libraries(spud_tests PRIVATE spud_dsp)
enable_testing()
add_test(NAME dsp COMMAND spud_tests)
# tempo and key accuracy on synthetic loops (slow, not a ctest): spud_bench [-v]
add_executable(spud_bench tests/AccuracyBench.cpp)
target_link_libraries(spud_bench PRIVATE spud_dsp)

if (SPUD_BUILD_HARNESS)
    juce_add_console_app(spud_harness PRODUCT_NAME "SpudHarness")
    target_sources(spud_harness PRIVATE tests/Harness.cpp ${SPUD_SOURCES})
    target_compile_definitions(spud_harness PRIVATE ${SPUD_DEFINES} ${SPUD_HEADLESS_DEFINES} JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(spud_harness PRIVATE spud_dsp SpudFonts SpudArt juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
