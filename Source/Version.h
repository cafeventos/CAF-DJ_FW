#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Versao de teste (CMake: -DCAFDJ_TESTE=ON): outro nome de arquivo, outro titulo e um numero
        proprio ("0.73-teste1"), para nao confundir com a versao normal. */
    inline bool isTestBuild()
    {
       #if defined (CAFDJ_TESTE)
        return true;
       #else
        return false;
       #endif
    }

    /** O numero que aparece na secao Sobre e no diagnostico. */
    inline juce::String appVersion()
    {
       #if defined (CAFDJ_TESTE)
        return CAFDJ_ROTULO_TESTE;
       #else
        return ProjectInfo::versionString;
       #endif
    }
}
