cmake_minimum_required(VERSION 3.22)

project(CAFDJ VERSION 0.72 LANGUAGES C CXX)   # versao do CAF-DJ (a mesma do LEIA-ME; aparece na secao Sobre)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: o "runtime" do Visual C++ vai dentro do CAF-DJ.exe.
# Assim o programa roda em qualquer Windows 10/11, sem instalar o Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ---------------------------------------------------------------------------
# JUCE: baixado automaticamente na primeira compilacao (versao fixa).
# ---------------------------------------------------------------------------
include(FetchContent)
set(CAFDJ_JUCE_VERSION "8.0.14")

FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/${CAFDJ_JUCE_VERSION}.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------------------
# O programa
# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
# SoundTouch 2.3.3 (LGPL 2.1, Olli Parviainen): muda o tom do sampler sem mudar a velocidade.
# ---------------------------------------------------------------------------
file(GLOB SOUNDTOUCH_SOURCES ThirdParty/soundtouch/source/SoundTouch/*.cpp)
add_library(soundtouch STATIC ${SOUNDTOUCH_SOURCES})
target_include_directories(soundtouch PUBLIC ThirdParty/soundtouch/include)
set_target_properties(soundtouch PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(soundtouch PRIVATE /W0)
else()
    target_compile_options(soundtouch PRIVATE -w)
endif()

# Versao de teste (ramo de uma novidade grande): CAF-DJ-teste.exe, com numero proprio.
option(CAFDJ_TESTE "Compilar a versao de teste" OFF)
set(CAFDJ_ROTULO_TESTE "0.74-beta1" CACHE STRING "Numero da versao de teste")

if(CAFDJ_TESTE)
    set(CAFDJ_PRODUTO "CAF-DJ-teste")
else()
    set(CAFDJ_PRODUTO "CAF-DJ")
endif()

juce_add_gui_app(CAFDJ
    PRODUCT_NAME "${CAFDJ_PRODUTO}"
    COMPANY_NAME "CAF-DJ"
    VERSION ${PROJECT_VERSION})

juce_generate_juce_header(CAFDJ)

# Todo o codigo do CAF-DJ menos o Main.cpp (usado tambem pelos testes automaticos).
set(CAFDJ_SOURCES
    Source/MainComponent.cpp
    Source/DeckPanel.cpp
    Source/DeckEngine.cpp
    Source/DeckLoop.cpp
    Source/ReadAhead.cpp
    Source/ShowMe.cpp
    Source/ShowMeTela.cpp
    Source/ShowMeWindow.cpp
    Source/DeckEffects.cpp
    Source/MixerPanel.cpp
    Source/WaveformView.cpp
    Source/Dialogs.cpp
    Source/AudioMemory.cpp
    Source/ConfigPages.cpp
    Source/Settings.cpp
    Source/Platform.cpp
    Source/AvatarView.cpp
    Source/AutoCaf.cpp
    Source/AutoCafPanel.cpp
    Source/Controller.cpp
    Source/ControllerMap.cpp
    Source/HotCues.cpp
    Source/Beats.cpp
    Source/Tags.cpp
    Source/Sampler.cpp
    Source/Library.cpp
    Source/Speech.cpp
    Source/AudioFormats.cpp
    Source/KeyDetect.cpp
    Source/Recorder.cpp
    Source/GridView.cpp
    Source/Loudness.cpp
    Source/Lang.cpp
    Source/TranslationEditor.cpp
    Source/NvdaInfo.cpp
    Source/NvdaVoice.cpp
    Source/Mic.cpp
    Source/Watchdog.cpp
    Source/TempoSource.cpp
    Source/ScrubSource.cpp)

target_sources(CAFDJ PRIVATE Source/Main.cpp ${CAFDJ_SOURCES})

if(CAFDJ_TESTE)
    target_compile_definitions(CAFDJ PRIVATE CAFDJ_TESTE=1 CAFDJ_ROTULO_TESTE="${CAFDJ_ROTULO_TESTE}")
endif()

target_compile_definitions(CAFDJ PRIVATE
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    # Sem DirectSound: so o Windows Audio (WASAPI). Procurar placas pelo DirectSound travava a
    # janela por segundos com a Hercules RMX 2 (dump de 05/11, dentro do dsound.dll).
    JUCE_DIRECTSOUND=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:CAFDJ,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:CAFDJ,JUCE_VERSION>")

if(MSVC)
    # Os textos falados tem acentos: o codigo-fonte e lido como UTF-8.
    target_compile_options(CAFDJ PRIVATE /utf-8)
    # Simbolos (CAF-DJ.pdb, fora do zip): traduzem a foto de um travamento (travou-*.dmp) em linhas do codigo.
    target_compile_options(CAFDJ PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(CAFDJ PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
endif()

# Show Me com zoom lento (0.74-beta1): o telao desenhado pela placa de video. So no Windows (a
# compilacao de conferencia no Linux nao tem os cabecalhos do OpenGL; la o zoom fica desligado).
if(WIN32)
    target_link_libraries(CAFDJ PRIVATE juce::juce_opengl)
endif()

target_link_libraries(CAFDJ
    PRIVATE
        soundtouch
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_gui_basics
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Testes automaticos (Tests/Tests.cpp): rodam a cada compilacao no GitHub.
# Se algum falhar, o CAF-DJ nao e publicado.
# ---------------------------------------------------------------------------
juce_add_console_app(CAFDJTests
    PRODUCT_NAME "CAF-DJ Testes"
    VERSION ${PROJECT_VERSION})

juce_generate_juce_header(CAFDJTests)
target_sources(CAFDJTests PRIVATE Tests/Tests.cpp ${CAFDJ_SOURCES})
target_include_directories(CAFDJTests PRIVATE Source)
# Arquivos de teste (um M4A pequeno, por exemplo), lidos direto da pasta do codigo.
target_compile_definitions(CAFDJTests PRIVATE CAFDJ_TEST_FILES="${CMAKE_CURRENT_SOURCE_DIR}/Tests/arquivos")

target_compile_definitions(CAFDJTests PRIVATE
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    # Sem DirectSound: so o Windows Audio (WASAPI). Procurar placas pelo DirectSound travava a
    # janela por segundos com a Hercules RMX 2 (dump de 05/11, dentro do dsound.dll).
    JUCE_DIRECTSOUND=0
    JUCE_APPLICATION_NAME_STRING="CAF-DJ"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:CAFDJTests,JUCE_VERSION>")

if(MSVC)
    target_compile_options(CAFDJTests PRIVATE /utf-8)
endif()

if(WIN32)
    target_link_libraries(CAFDJTests PRIVATE juce::juce_opengl)
endif()

target_link_libraries(CAFDJTests
    PRIVATE
        soundtouch
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_gui_basics
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)
