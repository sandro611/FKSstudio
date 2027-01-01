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
    add_compile_options(/MP /utf-8)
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
    ICON_BIG                  "${CMAKE_CURRENT_SOURCE_DIR}/Source/Assets/fks_icon.png"
    ICON_SMALL                "${CMAKE_CURRENT_SOURCE_DIR}/Source/Assets/fks_icon.png"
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
    ICON_BIG                  "${CMAKE_CURRENT_SOURCE_DIR}/Source/Assets/fks_icon.png"
    ICON_SMALL                "${CMAKE_CURRENT_SOURCE_DIR}/Source/Assets/fks_icon.png"
)

juce_generate_juce_header(FKStrackerStudio)

target_sources(FKStrackerStudio PRIVATE
    Source/Studio/StudioMain.cpp
    Source/Studio/StudioEngine.cpp
    Source/Studio/ArrangerView.cpp
    Source/Studio/SequencesView.cpp
    Source/Studio/PluginRack.cpp
    Source/Studio/CoreEffects.cpp
    Source/Studio/CoreInstruments.cpp
    Source/Studio/SliceScramblerProcessor.cpp
    Source/Studio/SliceScramblerEditor.cpp
    Source/Studio/FluxRackProcessor.cpp
    Source/Studio/FluxRackEditor.cpp
    Source/Studio/MasterRackProcessor.cpp
    Source/Studio/MasterRackEditor.cpp
    Source/Studio/MixerCoreProcessor.cpp
    Source/Studio/MixerCoreEditor.cpp
    Source/Studio/StemAnalyzerProcessor.cpp
    Source/Studio/StemAnalyzerEditor.cpp
    Source/Studio/StemDJMixerProcessor.cpp
    Source/Studio/StemDJMixerEditor.cpp
    Source/Studio/BeatToMidiProcessor.cpp
    Source/Studio/BeatToMidiEditor.cpp
    Source/Studio/MachineDrumProcessor.cpp
    Source/Studio/MachineDrumEditor.cpp
    Source/Studio/MetastasynthProcessor.cpp
    Source/Studio/MetastasynthEditor.cpp
    Source/Studio/NeverSamplerProcessor.cpp
    Source/Studio/NeverSamplerEditor.cpp
    Source/Studio/MixerView.cpp
    Source/Studio/PianoRollView.cpp
    Source/Studio/AudioClipPanel.cpp
    Source/Studio/BakeView.cpp
    Source/Studio/PlasticGenEngine.cpp
    Source/Studio/PlasticGenView.cpp
    Source/Studio/DustyDeckEngine.cpp
    Source/Studio/DustyDeckView.cpp
    Source/Studio/AutomationPanel.cpp
    Source/Studio/SampleBrowserPanel.cpp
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

# Audio Unit (AU) hosting is natively supported by JUCE 8 on macOS.
# Note: AAX cannot be hosted in third-party DAWs via JUCE (Avid's SDK is plugin-export only),
# and CLAP hosting requires an external third-party JUCE format wrapper (e.g. clap-juce-extensions).
if(APPLE)
    target_compile_definitions(FKStrackerStudio PUBLIC
        JUCE_PLUGINHOST_AU=1
    )
endif()

#  ASIO (Windows). Steinberg's ASIO SDK is dual-licensed under GNU GPLv3 for open-source projects.
#  On Windows, enable it automatically via FetchContent unless FKS_ENABLE_ASIO=OFF or a local
#  FKS_ASIO_SDK_DIR is supplied (e.g. -DFKS_ASIO_SDK_DIR=C:/SDKs/asiosdk).
option(FKS_ENABLE_ASIO "Enable Steinberg ASIO SDK on Windows under GNU GPLv3" ON)
set(FKS_ASIO_SDK_DIR "" CACHE PATH "Optional local folder of Steinberg's ASIO SDK (Windows only)")

if(WIN32 AND FKS_ENABLE_ASIO)
    if(NOT FKS_ASIO_SDK_DIR)
        FetchContent_Declare(
            asiosdk
            GIT_REPOSITORY https://github.com/audiosdk/asio.git
            GIT_TAG        HEAD
            GIT_SHALLOW    TRUE
        )
        FetchContent_GetProperties(asiosdk)
        if(NOT asiosdk_POPULATED)
            FetchContent_Populate(asiosdk)
        endif()
        set(FKS_ASIO_SDK_DIR "${asiosdk_SOURCE_DIR}")
    endif()

    if(EXISTS "${FKS_ASIO_SDK_DIR}/common/iasiodrv.h")
        message(STATUS "ASIO enabled using SDK at: ${FKS_ASIO_SDK_DIR}")
        foreach(fks_asio_target FKStrackerStudio FrankensteinTracker2)
            target_compile_definitions(${fks_asio_target} PUBLIC
                JUCE_ASIO=1
                JUCE_ASIO_USE_EXTERNAL_SDK=1
            )
            target_include_directories(${fks_asio_target} PRIVATE
                "${FKS_ASIO_SDK_DIR}/common"
                "${FKS_ASIO_SDK_DIR}/host"
                "${FKS_ASIO_SDK_DIR}/host/pc"
            )
        endforeach()
    else()
        message(WARNING "FKS_ENABLE_ASIO is ON, but iasiodrv.h was not found in ${FKS_ASIO_SDK_DIR}/common")
    endif()
endif()

target_link_libraries(FKStrackerStudio PRIVATE
    FKStrackerAssets
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_opengl
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
