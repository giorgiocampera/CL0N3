# CL0N3 · SWTD AUDIO – your hardware synth as a sample instrument.
# The plugin (VST3, AU on the Mac, LV2 on Linux) and the standalone app, with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
cmake_minimum_required (VERSION 3.22)

if (APPLE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()
if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# The version lives in VERSION (one line). It ends up in the file names of the downloads and in the DAW.
file (STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" CL0N3_VERSION LIMIT_COUNT 1)
string (STRIP "${CL0N3_VERSION}" CL0N3_VERSION)
project (CL0N3 VERSION ${CL0N3_VERSION} LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Core: plain C++, no JUCE. Take plan, cleaning and looping, instrument files.
# ---------------------------------------------------------------------------
add_library (cl0n3_core STATIC core/Plan.cpp core/Process.cpp core/Export.cpp)
target_include_directories (cl0n3_core PUBLIC core)
set_target_properties (cl0n3_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

option (CL0N3_BUILD_TESTS "Build core tests" ON)
if (CL0N3_BUILD_TESTS)
    enable_testing()
    add_executable (CoreTests tests/CoreTests.cpp)
    target_link_libraries (CoreTests PRIVATE cl0n3_core)
    add_test (NAME CoreTests COMMAND CoreTests)
endif()

option (CL0N3_BUILD_PLUGIN "Build the JUCE plugin" ON)
if (NOT CL0N3_BUILD_PLUGIN)
    return()
endif()

# ---------------------------------------------------------------------------
# JUCE: ./JUCE, -DSWTD_JUCE_PATH=..., or the pinned version from GitHub.
# ---------------------------------------------------------------------------
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory (JUCE)
elseif (DEFINED SWTD_JUCE_PATH)
    add_subdirectory ("${SWTD_JUCE_PATH}" JUCE)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable (JUCE)
endif()

set (CL0N3_FORMATS VST3 Standalone)
if (APPLE)
    list (APPEND CL0N3_FORMATS AU)
endif()
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list (APPEND CL0N3_FORMATS LV2)
endif()

juce_add_plugin (CL0N3
    PRODUCT_NAME "CL0N3"
    COMPANY_NAME "SWTD AUDIO"
    BUNDLE_ID "com.swtdaudio.cl0n3"
    LV2URI "https://github.com/swtdr34mz-afk/CL0N3"
    PLUGIN_MANUFACTURER_CODE Swtd
    PLUGIN_CODE Cl0n
    FORMATS ${CL0N3_FORMATS}
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "CL0N3 records your synthesizer through the audio input to make a sample instrument."
    HARDENED_RUNTIME_ENABLED FALSE)

juce_add_binary_data (CL0N3Data SOURCES
    resources/fonts/FiraSans-Regular.ttf
    resources/fonts/FiraSans-SemiBold.ttf
    resources/fonts/FiraSans-Bold.ttf
    resources/fonts/DejaVuSansMono.ttf)
set_target_properties (CL0N3Data PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources (CL0N3 PRIVATE
    app/Processor.cpp
    app/Editor.cpp
    app/Widgets.cpp
    app/Recorder.cpp
    app/Session.cpp)

target_include_directories (CL0N3 PRIVATE app swtd-core)

target_compile_definitions (CL0N3 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

option (CL0N3_SELFTEST "Test builds only: snapshots and the processor test" OFF)
if (CL0N3_SELFTEST)
    target_compile_definitions (CL0N3 PUBLIC CL0N3_SELFTEST=1)
endif()

# Local test builds on machines without every Linux dev package.
option (CL0N3_MINIMAL_LINUX "No ALSA/JACK/Xrandr/Xinerama/Xcursor (local tests only)" OFF)
if (CL0N3_MINIMAL_LINUX)
    target_compile_definitions (CL0N3 PUBLIC JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
endif()

target_link_libraries (CL0N3
    PRIVATE
        cl0n3_core
        CL0N3Data
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_devices
        juce::juce_audio_formats
        ${CMAKE_DL_LIBS}
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Test builds: a whole sampling session against a simulated synth, through the processor as a DAW drives it.
if (CL0N3_SELFTEST)
    juce_add_console_app (ProcessorTest PRODUCT_NAME "ProcessorTest")
    target_sources (ProcessorTest PRIVATE tests/ProcessorTest.cpp)
    target_link_libraries (ProcessorTest PRIVATE CL0N3)
    get_target_property (_juce_mods juce::juce_core INTERFACE_INCLUDE_DIRECTORIES)
    target_include_directories (ProcessorTest PRIVATE app core swtd-core ${_juce_mods})
    target_compile_definitions (ProcessorTest PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_MODULE_AVAILABLE_juce_audio_basics=1
        JUCE_MODULE_AVAILABLE_juce_audio_devices=1 JUCE_MODULE_AVAILABLE_juce_audio_processors=1 JUCE_MODULE_AVAILABLE_juce_events=1
        JUCE_MODULE_AVAILABLE_juce_gui_basics=1 JUCE_MODULE_AVAILABLE_juce_graphics=1 JUCE_MODULE_AVAILABLE_juce_data_structures=1
        JUCE_MODULE_AVAILABLE_juce_core=1 JUCE_MODULE_AVAILABLE_juce_gui_extra=1 JUCE_MODULE_AVAILABLE_juce_audio_utils=1
        JUCE_MODULE_AVAILABLE_juce_audio_formats=1 JUCE_STANDALONE_APPLICATION=0)
    add_test (NAME ProcessorTest COMMAND ProcessorTest)
endif()
