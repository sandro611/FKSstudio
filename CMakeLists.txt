cmake_minimum_required(VERSION 3.22)

project(FrankensteinTracker2 VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#  Fetch JUCE if it is not already present. Pin the version so a build now and a
#  build in six months produce the same plugin.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

#  MSVC compiles one file at a time unless told otherwise. /MP uses every core, which
#  shortens the build (and on a CI runner, the minutes it is billed for).
if(MSVC)
    add_compile_options(/MP)
endif()

juce_add_plugin(FrankensteinTracker2
    COMPANY_NAME              "Open Audio"
    IS_SYNTH                  TRUE
    NEEDS_MIDI_OUTPUT         TRUE
    NEEDS_MIDI_INPUT          TRUE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    PLUGIN_MANUFACTURER_CODE  Oaud
    PLUGIN_CODE               Ft2a
    FORMATS                   VST3 Standalone
    PRODUCT_NAME              "FKStracker"
)

juce_generate_juce_header(FrankensteinTracker2)

#  The logo, built into the plugin (BinaryData::logo_png).
juce_add_binary_data(FKStrackerAssets SOURCES Source/Assets/logo.png)

target_sources(FrankensteinTracker2 PRIVATE
    Source/Processor.cpp
    Source/Editor.cpp
    Source/FxPanel.cpp
)

target_compile_definitions(FrankensteinTracker2 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(FrankensteinTracker2 PRIVATE
    FKStrackerAssets
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

#  ---- FKStracker Studio --------------------------------------------------------------------------
#  A standalone app with an arranger: tracker lanes (each one a complete FKStracker), a timeline,
#  its own transport and tempo, MIDI clock in and out, and audio device settings.
juce_add_gui_app(FKStrackerStudio
    PRODUCT_NAME              "FKStracker Studio"
    COMPANY_NAME              "Open Audio"
    VERSION                   0.1.0
)

juce_generate_juce_header(FKStrackerStudio)

target_sources(FKStrackerStudio PRIVATE
    Source/Studio/StudioMain.cpp
    Source/Studio/StudioEngine.cpp
    Source/Studio/ArrangerView.cpp
    Source/Studio/PluginRack.cpp
    Source/Studio/MixerView.cpp
        Source/Studio/PianoRollView.cpp
    Source/Processor.cpp
    Source/Editor.cpp
    Source/FxPanel.cpp
)

target_compile_definitions(FKStrackerStudio PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=1
)

#  ASIO (Windows). Steinberg's ASIO SDK is not part of this repository and has its own licence:
#  download it yourself and point this option at the folder, e.g.
#      cmake -S . -B build -DFKS_ASIO_SDK_DIR=C:/SDKs/asiosdk
set(FKS_ASIO_SDK_DIR "" CACHE PATH "Folder of Steinberg's ASIO SDK (turns ASIO on in FKStracker Studio, Windows only)")
if(WIN32 AND FKS_ASIO_SDK_DIR)
    target_compile_definitions(FKStrackerStudio PUBLIC JUCE_ASIO=1)
    target_include_directories(FKStrackerStudio PRIVATE
        "${FKS_ASIO_SDK_DIR}/common" "${FKS_ASIO_SDK_DIR}/host" "${FKS_ASIO_SDK_DIR}/host/pc")
endif()

target_link_libraries(FKStrackerStudio PRIVATE
    FKStrackerAssets
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
