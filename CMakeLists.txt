cmake_minimum_required(VERSION 3.22)

# ---------------------------------------------------------------------------
# Plataformas: macOS (Apple Silicon nativo por defecto) y Windows x64 (MSVC).
# Estas variables deben fijarse ANTES de project().
# ---------------------------------------------------------------------------
option(KUMDRUMS_UNIVERSAL "macOS: binario universal (arm64;x86_64) en lugar de arm64 nativo" OFF)

if(APPLE)
    if(KUMDRUMS_UNIVERSAL)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    else()
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
    endif()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Version minima de macOS")
endif()

# Windows: runtime de MSVC estatico -> el usuario no necesita instalar el VC++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(KumDrums VERSION 0.1.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── JUCE ─────────────────────────────────────────────────────────────────────
# Use a local checkout with -DKUMDRUMS_JUCE_PATH=/path/to/JUCE, otherwise fetch it.
set(KUMDRUMS_JUCE_PATH "" CACHE PATH "Local JUCE checkout (optional)")
if(KUMDRUMS_JUCE_PATH)
    add_subdirectory(${KUMDRUMS_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.15
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ── Engine sources (shared by the plugin and the tests) ──────────────────────
set(KUMDRUMS_ENGINE_SOURCES
    Source/Streaming/StreamRing.cpp
    Source/Streaming/SampleSource.cpp
    Source/Streaming/SamplePool.cpp
    Source/Streaming/ReaderPool.cpp
    Source/Streaming/DiskStreamer.cpp
    Source/Streaming/StreamCursor.cpp
    Source/Core/KitModel.cpp
    Source/Core/DrumTaxonomy.cpp
    Source/Core/MidiMap.cpp
    Source/Parsing/SfzParser.cpp
    Source/Parsing/DrumGizmoParser.cpp
    Source/Parsing/KitParser.cpp
    Source/Engine/LayerSelector.cpp
    Source/Engine/ResamplingReader.cpp
    Source/Engine/DrumVoice.cpp
    Source/Engine/VoiceManager.cpp
    Source/Engine/DrumEngine.cpp
    Source/Parsing/KitLoader.cpp
    Source/Parsing/KitMerger.cpp
)

set(KUMDRUMS_PLUGIN_SOURCES
    Source/Engine/ChannelMixer.cpp
    Source/Engine/MasterBus.cpp
    Source/Library/KitLibrary.cpp
    Source/Library/KitInstaller.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/GUI/Theme.cpp
    Source/GUI/BrutalistLookAndFeel.cpp
    Source/GUI/DrumPieces.cpp
    Source/GUI/KitView.cpp
    Source/GUI/ArticulationPanel.cpp
    Source/GUI/MixerPanel.cpp
    Source/GUI/ChannelStripPanel.cpp
    Source/GUI/ChannelsPanel.cpp
    Source/GUI/PiecePanel.cpp
    Source/GUI/BusStripPanel.cpp
    Source/GUI/EqView.cpp
    Source/GUI/MasterFxPanel.cpp
    Source/GUI/KitBrowser.cpp
)

set(KUMDRUMS_COMMON_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)

# ── Plugin target ────────────────────────────────────────────────────────────
# Copiar a ~/Library/Audio/Plug-Ins es opcional: -DKUMDRUMS_COPY_AFTER_BUILD=ON
option(KUMDRUMS_COPY_AFTER_BUILD "Instalar VST3/AU en ~/Library/Audio/Plug-Ins al compilar" OFF)

# AU solo existe en macOS.
if(APPLE)
    set(KUMDRUMS_FORMATS VST3 AU Standalone)
else()
    set(KUMDRUMS_FORMATS VST3 Standalone)
endif()

# Tipografias de la interfaz, las mismas de KumAmp (SIL OFL, ver Resources/Fonts/OFL-*.txt).
juce_add_binary_data(KumDrumsFonts
    HEADER_NAME KumDrumsFontData.h
    NAMESPACE KumDrumsFontData
    SOURCES
        Resources/Fonts/Jost-Regular.ttf
        Resources/Fonts/Jost-SemiBold.ttf
        Resources/Fonts/Jost-Black.ttf
        Resources/Fonts/IBMPlexMono-Regular.ttf
        Resources/Fonts/IBMPlexMono-Medium.ttf)
set_target_properties(KumDrumsFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

juce_add_plugin(KumDrums
    PRODUCT_NAME                  "KumDrums"
    COMPANY_NAME                  "KumAmp Audio"
    BUNDLE_ID                     com.kumampaudio.kumdrums
    PLUGIN_MANUFACTURER_CODE      Kumo
    PLUGIN_CODE                   KDrm
    FORMATS                       ${KUMDRUMS_FORMATS}
    IS_SYNTH                      TRUE
    NEEDS_MIDI_INPUT              TRUE
    NEEDS_MIDI_OUTPUT             FALSE
    IS_MIDI_EFFECT                FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS   FALSE
    VST3_CATEGORIES               Instrument Drum Sampler
    AU_MAIN_TYPE                  kAudioUnitType_MusicDevice
    HARDENED_RUNTIME_ENABLED      TRUE
    COPY_PLUGIN_AFTER_BUILD       ${KUMDRUMS_COPY_AFTER_BUILD})

target_sources(KumDrums PRIVATE ${KUMDRUMS_PLUGIN_SOURCES} ${KUMDRUMS_ENGINE_SOURCES})
target_include_directories(KumDrums PRIVATE Source)
target_compile_definitions(KumDrums PUBLIC
    ${KUMDRUMS_COMMON_DEFINITIONS}
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(KumDrums
    PRIVATE
        KumDrumsFonts
        juce::juce_cryptography
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ── Tests ────────────────────────────────────────────────────────────────────
juce_add_console_app(KumDrumsTests PRODUCT_NAME "KumDrumsTests")
target_sources(KumDrumsTests PRIVATE
    Tests/TestMain.cpp
    Tests/StreamingTests.cpp
    Tests/ParserTests.cpp
    Tests/VoiceTests.cpp
    Tests/ProcessorTests.cpp
    ${KUMDRUMS_PLUGIN_SOURCES}
    ${KUMDRUMS_ENGINE_SOURCES})
target_include_directories(KumDrumsTests PRIVATE Source)
target_compile_definitions(KumDrumsTests PRIVATE ${KUMDRUMS_COMMON_DEFINITIONS})
target_link_libraries(KumDrumsTests
    PRIVATE
        KumDrumsFonts
        juce::juce_cryptography
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ── Kit probe (load a real kit, render a test pattern per bus) ───────────────
juce_add_console_app(KumDrumsKitProbe PRODUCT_NAME "KumDrumsKitProbe")
target_sources(KumDrumsKitProbe PRIVATE Tools/KitProbe.cpp ${KUMDRUMS_ENGINE_SOURCES})
target_include_directories(KumDrumsKitProbe PRIVATE Source)
target_compile_definitions(KumDrumsKitProbe PRIVATE ${KUMDRUMS_COMMON_DEFINITIONS})
target_link_libraries(KumDrumsKitProbe
    PRIVATE
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ── Editor snapshot (renders the GUI to PNG with a kit loaded) ───────────────
juce_add_console_app(KumDrumsSnapshot PRODUCT_NAME "KumDrumsSnapshot")
target_sources(KumDrumsSnapshot PRIVATE Tools/Snapshot.cpp ${KUMDRUMS_PLUGIN_SOURCES} ${KUMDRUMS_ENGINE_SOURCES})
target_include_directories(KumDrumsSnapshot PRIVATE Source)
target_compile_definitions(KumDrumsSnapshot PRIVATE ${KUMDRUMS_COMMON_DEFINITIONS})
target_link_libraries(KumDrumsSnapshot
    PRIVATE
        KumDrumsFonts
        juce::juce_cryptography
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ── Host check (full plugin + kit + MIDI file, reports what sounded) ─────────
juce_add_console_app(KumDrumsHostCheck PRODUCT_NAME "KumDrumsHostCheck")
target_sources(KumDrumsHostCheck PRIVATE Tools/HostCheck.cpp ${KUMDRUMS_PLUGIN_SOURCES} ${KUMDRUMS_ENGINE_SOURCES})
target_include_directories(KumDrumsHostCheck PRIVATE Source)
target_compile_definitions(KumDrumsHostCheck PRIVATE ${KUMDRUMS_COMMON_DEFINITIONS})
target_link_libraries(KumDrumsHostCheck
    PRIVATE
        KumDrumsFonts
        juce::juce_cryptography
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
