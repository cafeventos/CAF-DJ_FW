cmake_minimum_required(VERSION 3.22)

project(CAFDJ VERSION 0.81 LANGUAGES C CXX)   # versao do CAF-DJ (a mesma do LEIA-ME; aparece na secao Sobre)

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
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/CorrigeJuce.cmake)
cafdj_corrige_juce("${juce_SOURCE_DIR}")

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

# ---------------------------------------------------------------------------
# TagLib 2.1.1 (LGPL 2.1 / MPL 1.1): le e grava as tags das faixas (editor de tags, 0.80). Versao fixa,
# baixada na primeira compilacao, com o utfcpp (submodulo). Biblioteca estatica, sem zlib (so serve
# para quadros ID3 comprimidos, rarissimos) e com o mesmo runtime do Visual C++ do CAF-DJ.
# ---------------------------------------------------------------------------
FetchContent_Declare(taglib
    GIT_REPOSITORY https://github.com/taglib/taglib.git
    GIT_TAG v2.1.1
    GIT_SHALLOW TRUE
    GIT_SUBMODULES 3rdparty/utfcpp)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_BINDINGS OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(ENABLE_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
FetchContent_MakeAvailable(taglib)
set_target_properties(tag PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Dentro da nossa compilacao a TagLib nao publica as pastas dos cabecalhos (so na instalacao): cada formato
# fica numa pasta (mpeg/id3v2, mp4, riff/wav...). O CAF-DJ inclui pelo nome do arquivo, como a TagLib instalada.
file(GLOB_RECURSE CAFDJ_TAGLIB_HEADERS ${taglib_SOURCE_DIR}/taglib/*.h)
set(CAFDJ_TAGLIB_INCLUDES ${taglib_BINARY_DIR} ${taglib_BINARY_DIR}/taglib)
foreach(cabecalho ${CAFDJ_TAGLIB_HEADERS})
    get_filename_component(pasta ${cabecalho} DIRECTORY)
    list(APPEND CAFDJ_TAGLIB_INCLUDES ${pasta})
endforeach()
list(REMOVE_DUPLICATES CAFDJ_TAGLIB_INCLUDES)
target_include_directories(tag INTERFACE "$<BUILD_INTERFACE:${CAFDJ_TAGLIB_INCLUDES}>")

# ---------------------------------------------------------------------------
# Stems com IA, etapa 0 (0.74-beta4): demucs.cpp (MIT, Sevag H), a separacao Demucs v4 em C++, e
# o Eigen (MPL 2.0), de que ele depende. Versoes fixas; baixados na primeira compilacao. O
# SOURCE_SUBDIR inexistente faz o FetchContent so baixar (sem rodar os CMakeLists deles, que pedem
# OpenBLAS e OpenMP). O modelo (84 MB) nao fica aqui: e baixado pelo GitHub Actions e vai no zip.
# ---------------------------------------------------------------------------
set(CAFDJ_DEMUCS_COMMIT 4edae497a114de1ccb17ac9b4a2b8fc0144714d7)
set(CAFDJ_EIGEN_COMMIT dd8c71e62852b2fe429edb6682ac91fd1c578a26)

FetchContent_Declare(demucscpp
    URL https://github.com/sevagh/demucs.cpp/archive/${CAFDJ_DEMUCS_COMMIT}.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR naoexiste)
FetchContent_Declare(eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/${CAFDJ_EIGEN_COMMIT}/eigen-${CAFDJ_EIGEN_COMMIT}.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR naoexiste)
FetchContent_MakeAvailable(demucscpp eigen)

# O demucs.cpp abre o modelo com fopen, que no Windows nao abre pastas com acento (ex.: "Area de
# Trabalho" no OneDrive). Uma copia do codigo troca so essa chamada por uma que aceita acentos.
set(CAFDJ_DEMUCS_SRC ${CMAKE_BINARY_DIR}/demucs_cafdj)
file(MAKE_DIRECTORY ${CAFDJ_DEMUCS_SRC})
file(GLOB DEMUCS_ORIGINAIS ${demucscpp_SOURCE_DIR}/src/*.cpp ${demucscpp_SOURCE_DIR}/src/*.hpp)
set(DEMUCS_SOURCES)
foreach(original ${DEMUCS_ORIGINAIS})
    get_filename_component(nome ${original} NAME)
    file(READ ${original} texto)
    if(nome STREQUAL "model_load.cpp")
        string(REPLACE "fopen(model_file.c_str(), \"rb\")" "cafdj_abre_modelo(model_file)" texto "${texto}")
        set(texto "#include \"StemsAbreModelo.h\"\n${texto}")
    endif()
    set(destino ${CAFDJ_DEMUCS_SRC}/${nome})
    set(antigo "")
    if(EXISTS ${destino})
        file(READ ${destino} antigo)
    endif()
    if(NOT antigo STREQUAL texto)
        file(WRITE ${destino} "${texto}")
    endif()
    if(nome MATCHES "\\.cpp$")
        list(APPEND DEMUCS_SOURCES ${destino})
    endif()
endforeach()

add_library(demucs STATIC ${DEMUCS_SOURCES})
target_include_directories(demucs SYSTEM PUBLIC ${CAFDJ_DEMUCS_SRC} ${eigen_SOURCE_DIR})
target_include_directories(demucs PRIVATE Source)
target_compile_definitions(demucs PUBLIC EIGEN_MPL2_ONLY)
target_compile_definitions(demucs PRIVATE NDEBUG)
set_target_properties(demucs PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    # Sem /arch:AVX2: funciona em qualquer processador de 64 bits (o teste mede o pior caso).
    target_compile_options(demucs PRIVATE /W0 /bigobj /O2 /Ob2 /fp:fast)
else()
    target_compile_options(demucs PRIVATE -w -O3 -fno-math-errno -freciprocal-math -fno-signed-zeros)
endif()

# Versao de teste (ramo de uma novidade grande): CAF-DJ-teste.exe, com numero proprio.
option(CAFDJ_TESTE "Compilar a versao de teste" OFF)
set(CAFDJ_ROTULO_TESTE "0.82-beta3" CACHE STRING "Numero da versao de teste")

if(CAFDJ_TESTE)
    set(CAFDJ_PRODUTO "CAF-DJ-teste")
else()
    set(CAFDJ_PRODUTO "CAF-DJ")
endif()

juce_add_gui_app(CAFDJ
    PRODUCT_NAME "${CAFDJ_PRODUTO}"
    COMPANY_NAME "CAF-DJ"
    # Icone do .exe (0.75, decisao do DJ): o DJ de oculos rosa no grande, so o texto no pequeno.
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/msix/Assets/icone-grande.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/msix/Assets/icone-pequeno.png"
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
    Source/PadFx2.cpp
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
    Source/AnaliseBiblioteca.cpp
    Source/AvisoSemSom.cpp
    Source/TagsArquivo.cpp
    Source/EditorTags.cpp
    Source/Recorder.cpp
    Source/GridView.cpp
    Source/Loudness.cpp
    Source/Lang.cpp
    Source/TranslationEditor.cpp
    Source/Traducoes.cpp
    Source/NvdaInfo.cpp
    Source/NvdaVoice.cpp
    Source/Mic.cpp
    Source/Watchdog.cpp
    Source/Queda.cpp
    Source/CaixaArquivo.cpp
    Source/TempoSource.cpp
    Source/ScrubSource.cpp
    Source/Stems.cpp
    Source/StemsDeck.cpp)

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
        tag
        demucs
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
        tag
        demucs
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_gui_basics
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)
