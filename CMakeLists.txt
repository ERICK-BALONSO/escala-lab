cmake_minimum_required(VERSION 3.22)
project(EscalaLab VERSION 0.15.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: usa una copia local si existe (JUCE_DIR), si no la descarga.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(EscalaLab
    COMPANY_NAME "MonoBoy"
    BUNDLE_ID "com.escalalab.plugin"
    PLUGIN_MANUFACTURER_CODE Eslb
    PLUGIN_CODE EsLb
    PRODUCT_NAME "MonoBoy-Lab"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "MonoBoy-Lab usa el microfono para pasar tu tarareo a notas MIDI"
    COPY_PLUGIN_AFTER_BUILD FALSE
    ICON_BIG Assets/icon.png
    VST3_CATEGORIES Instrument Generator
    FORMATS VST3 Standalone)

juce_add_binary_data(EscalaLabAssets SOURCES Assets/logo.png)

target_sources(EscalaLab PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/PianoRoll.cpp
    Source/MelodyGenerator.cpp
    Source/SongAnalyzer.cpp
    Source/KeyDetector.cpp
    Source/SongLayers.cpp
    Source/LayerSplitter.cpp
    Source/MidiClipboard.cpp
    Source/FileDrag.cpp
    Source/FlScript.cpp
    Source/SongPanel.cpp
    Source/AiSeparator.cpp
    Source/MidiTranscriber.cpp
    Source/MelodyDetector.cpp
    Source/VoicePanel.cpp)

target_include_directories(EscalaLab PRIVATE ThirdParty/onnxruntime)

target_compile_definitions(EscalaLab PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(EscalaLab
    PRIVATE EscalaLabAssets juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Pruebas (opcional): cmake -DESCALALAB_TESTS=ON
option(ESCALALAB_TESTS "Compilar pruebas" OFF)
if(ESCALALAB_TESTS)
    set(TEST_SOURCES
        Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PianoRoll.cpp Source/MelodyGenerator.cpp Source/SongAnalyzer.cpp Source/KeyDetector.cpp Source/SongLayers.cpp Source/LayerSplitter.cpp Source/MidiClipboard.cpp Source/FileDrag.cpp Source/FlScript.cpp Source/SongPanel.cpp
        Source/AiSeparator.cpp Source/MidiTranscriber.cpp Source/MelodyDetector.cpp Source/VoicePanel.cpp)
    set(TEST_TARGETS EscalaLabTests)
    juce_add_console_app(EscalaLabTests PRODUCT_NAME "EscalaLabTests")
    target_sources(EscalaLabTests PRIVATE Tests/Tests.cpp ${TEST_SOURCES})
    if(WIN32)   # arrastrar archivos con el mouse de verdad
        juce_add_console_app(DragTest PRODUCT_NAME "DragTest")
        target_sources(DragTest PRIVATE Tests/DragTest.cpp ${TEST_SOURCES})
        list(APPEND TEST_TARGETS DragTest)
    endif()
    foreach(t ${TEST_TARGETS})
        target_include_directories(${t} PRIVATE ThirdParty/onnxruntime)
        target_compile_definitions(${t} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
        target_link_libraries(${t} PRIVATE EscalaLabAssets juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_recommended_config_flags)
    endforeach()
endif()
