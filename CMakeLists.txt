cmake_minimum_required(VERSION 3.22)
project(SLCR VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
# Static MSVC runtime: the .vst3 works without the VC++ redistributable installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    # keep symbols (a separate .pdb) so a crash in a host can be traced to a line
    add_compile_options("$<$<CONFIG:Release>:/Zi>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")
endif()

# Use a local JUCE checkout if JUCE_DIR is given, otherwise download it.
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(SLCR_FORMATS VST3 AU)
else()
    set(SLCR_FORMATS VST3)
endif()

# PLUGIN_CODE and PLUGIN_MANUFACTURER_CODE must never change, or saved projects lose the plugin.
juce_add_plugin(SLCR
    COMPANY_NAME "SLCR"
    PLUGIN_MANUFACTURER_CODE Slcr
    PLUGIN_CODE Slc1
    FORMATS ${SLCR_FORMATS}
    PRODUCT_NAME "SLCR"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(SLCR_SOURCES source/PluginProcessor.cpp source/PluginEditor.cpp source/Widgets.cpp source/Pages.cpp)
target_sources(SLCR PRIVATE ${SLCR_SOURCES})
target_include_directories(SLCR PRIVATE engine source)

set(SLCR_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1)
target_compile_definitions(SLCR PUBLIC ${SLCR_DEFS})

# Headless Linux CI/dev boxes may lack some X11 extension headers; these are optional for us.
if(UNIX AND NOT APPLE)
    target_compile_definitions(SLCR PUBLIC
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0)
endif()

target_link_libraries(SLCR
    PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Link-time optimisation is left off on Windows: it was implicated in a crash-on-click in FL Studio (see ShiverMill).
if(NOT WIN32)
    target_link_libraries(SLCR PUBLIC juce::juce_recommended_lto_flags)
endif()

# ---- headless test harness (not part of the plugin build)
option(SLCR_BUILD_TESTS "Build the headless test app" OFF)
if(SLCR_BUILD_TESTS)
    juce_add_console_app(SLCRTest PRODUCT_NAME "SLCRTest")
    target_sources(SLCRTest PRIVATE tests/PluginTest.cpp ${SLCR_SOURCES})
    target_include_directories(SLCRTest PRIVATE engine source)
    target_compile_definitions(SLCRTest PRIVATE ${SLCR_DEFS}
        JucePlugin_Name="SLCR" JUCE_MODAL_LOOPS_PERMITTED=1)
    if(UNIX AND NOT APPLE)
        target_compile_definitions(SLCRTest PRIVATE JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0)
        target_link_libraries(SLCRTest PRIVATE X11) # the test keeps an X connection open (see main)
    endif()
    target_link_libraries(SLCRTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)

    add_executable(SLCRRender tools/render.cpp)
    target_include_directories(SLCRRender PRIVATE engine)
endif()
