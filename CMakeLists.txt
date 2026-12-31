cmake_minimum_required(VERSION 3.22)
project(majonez VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  # one runtime for everything (static, so the plugin needs nothing installed next to it)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(MAJONEZ_TESTS "Build the offline test harness" OFF)
option(MAJONEZ_LTO "Link-time optimisation" ON)

# ---------------------------------------------------------------- dependencies
# For a local build without downloading, point FETCHCONTENT_SOURCE_DIR_JUCE (and _SST_FILTERS, _SST_BASIC_BLOCKS)
# at existing checkouts.
include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 9.0.7
  GIT_SHALLOW TRUE)
# header-only: SOURCE_SUBDIR points nowhere, so their own CMake (which wants CPM) is never run
FetchContent_Declare(sst_filters
  GIT_REPOSITORY https://github.com/surge-synthesizer/sst-filters.git
  GIT_TAG 67fcbae3888aabbd0dd52d4a6794d0d7faaa4038
  SOURCE_SUBDIR do-not-configure)
FetchContent_Declare(sst_basic_blocks
  GIT_REPOSITORY https://github.com/surge-synthesizer/sst-basic-blocks.git
  GIT_TAG 1d8ea2294d9b7dfe13d986b2e2b439ea80fde160
  SOURCE_SUBDIR do-not-configure)
FetchContent_MakeAvailable(JUCE sst_filters sst_basic_blocks)

# ---------------------------------------------------------------- the plugin
juce_add_plugin(majonez
  COMPANY_NAME "majonez"
  PRODUCT_NAME "majonez"
  PLUGIN_NAME "majonez"
  DESCRIPTION "a swarm synthesizer"
  BUNDLE_ID "com.majonez.majonez"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  PLUGIN_MANUFACTURER_CODE Mjnz
  PLUGIN_CODE Mjz1
  VST3_CATEGORIES Instrument Synth
  VST3_AUTO_MANIFEST FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  FORMATS VST3)

# KORALE: the DSP of Emilie Gillet's Beads (MIT), desktop flavour (TEST)
file(GLOB MUTABLE_SOURCES third_party/mutable/beads/*.cc third_party/mutable/beads/dsp/*.cc
                          third_party/mutable/stmlib/dsp/*.cc third_party/mutable/stmlib/utils/*.cc)
add_library(mutable_beads STATIC ${MUTABLE_SOURCES})
target_include_directories(mutable_beads PUBLIC third_party/mutable)
target_compile_definitions(mutable_beads PRIVATE TEST _USE_MATH_DEFINES=1)
if(MSVC)
  target_compile_options(mutable_beads PRIVATE /w)
else()
  target_compile_options(mutable_beads PRIVATE -O2 -w)
endif()

juce_add_binary_data(majonez_data SOURCES
  resources/fonts/DMSans-Regular.ttf resources/fonts/DMSans-Medium.ttf resources/fonts/DMSans-Bold.ttf
  resources/fonts/DMMono-Regular.ttf resources/fonts/DMMono-Medium.ttf)

# the engine and the effects as a library, shared by the plugin and the test harness
file(GLOB MAJONEZ_CORE CONFIGURE_DEPENDS src/fx/*.cpp src/engine/*.cpp)
file(GLOB MAJONEZ_UI CONFIGURE_DEPENDS src/*.cpp src/ui/*.cpp)
add_library(majonez_core STATIC ${MAJONEZ_CORE})
target_include_directories(majonez_core PUBLIC src src/fx third_party ${sst_filters_SOURCE_DIR}/include ${sst_basic_blocks_SOURCE_DIR}/include)
target_compile_definitions(majonez_core PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_MP3AUDIOFORMAT=0
  JUCE_MODAL_LOOPS_PERMITTED=0 JUCE_STRICT_REFCOUNTEDPOINTER=1
  _USE_MATH_DEFINES=1 SIMDE_UNAVAILABLE=1
  MAJONEZ_DEV_IRS="${CMAKE_SOURCE_DIR}/resources/irs")
target_link_libraries(majonez_core
  PUBLIC juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags
  PRIVATE mutable_beads)
if(MSVC)
  target_compile_options(majonez_core PUBLIC /utf-8 /Zc:__cplusplus /bigobj)
endif()

target_sources(majonez PRIVATE ${MAJONEZ_UI})
target_link_libraries(majonez PRIVATE majonez_core majonez_data juce::juce_recommended_warning_flags)
if(MAJONEZ_LTO)
  target_link_libraries(majonez PUBLIC juce::juce_recommended_lto_flags)
endif()

# the factory IRs travel inside the bundle: majonez.vst3/Contents/Resources/IRs
get_target_property(_vst3_bundle majonez_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
add_custom_command(TARGET majonez_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/resources/irs" "${_vst3_bundle}/Contents/Resources/IRs"
  VERBATIM)

# ---------------------------------------------------------------- tests: an offline renderer (no host, no editor)
if(MAJONEZ_TESTS)
  juce_add_console_app(majonez_enginetest PRODUCT_NAME "majonez_enginetest")
  target_sources(majonez_enginetest PRIVATE tests/EngineTest.cpp)
  target_link_libraries(majonez_enginetest PRIVATE majonez_core)
endif()
if(MAJONEZ_TESTS AND EXISTS "${CMAKE_SOURCE_DIR}/tests/Tests.cpp")
  juce_add_console_app(majonez_tests PRODUCT_NAME "majonez_tests")
  file(GLOB MAJONEZ_UI_ONLY CONFIGURE_DEPENDS src/ui/*.cpp)
  target_sources(majonez_tests PRIVATE tests/Tests.cpp tests/Stress.cpp tests/Features.cpp tests/Tables.cpp tests/Envelope.cpp tests/Fixes.cpp tests/Batch3.cpp tests/Batch4.cpp tests/Samples.cpp tests/Quality.cpp tests/Fm.cpp tests/Nodes.cpp tests/Refract.cpp src/PluginProcessor.cpp src/Presets.cpp src/LegatoPresets.cpp src/TableLibrary.cpp src/TableCatalogue.cpp src/PluginEditor.cpp src/UserSettings.cpp ${MAJONEZ_UI_ONLY})
  target_compile_definitions(majonez_tests PRIVATE JucePlugin_Name="majonez" JucePlugin_VersionString="${PROJECT_VERSION}"
    JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0
    JucePlugin_Build_Standalone=0 JUCE_STANDALONE_APPLICATION=1)
  target_include_directories(majonez_tests PRIVATE src)
  target_link_libraries(majonez_tests PRIVATE majonez_core majonez_data)
endif()
