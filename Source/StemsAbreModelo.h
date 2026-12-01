#pragma once

// Usado so pela copia do demucs.cpp que o CMakeLists.txt monta (model_load.cpp): abre o arquivo do
// modelo dos stems aceitando acentos no caminho. O fopen do Windows le o caminho na pagina de codigo
// antiga e nao acha "C:\Users\Joao\OneDrive\Area de Trabalho" com os acentos; o _wfopen acha.

#include <cstdio>
#include <string>

#if defined (_WIN32)
 #include <filesystem>

inline std::FILE* cafdj_abre_modelo (const std::string& caminhoUtf8)
{
    return _wfopen (std::filesystem::u8path (caminhoUtf8).c_str(), L"rb");
}
#else
inline std::FILE* cafdj_abre_modelo (const std::string& caminhoUtf8)
{
    return std::fopen (caminhoUtf8.c_str(), "rb");
}
#endif
