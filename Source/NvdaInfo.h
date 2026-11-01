#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** O que o NVDA instalado faz com o volume dos outros programas enquanto fala (o "ducking").
        So LE a configuracao do NVDA (%APPDATA%\nvda): nunca escreve nela, porque o NVDA regrava
        os proprios arquivos ao salvar e ao fechar. Para mudar, o DJ usa o proprio NVDA (um perfil
        ligado ao CAF-DJ), e o CAF-DJ ensina o caminho. */
    namespace NvdaInfo
    {
        struct Ducking
        {
            bool found = false;         // achou o nvda.ini
            int mode = 0;               // 0 = nao abaixa, 1 = abaixa enquanto fala, 2 = abaixa sempre
            juce::String profile;       // perfil do NVDA ligado ao CAF-DJ (vazio = nenhum)
            bool profileSetsMode = false;
        };

        /** Pasta da configuracao do NVDA instalado. */
        juce::File defaultFolder();

        /** O modo que vale com o CAF-DJ em foco: o do perfil ligado ao caf-dj, se ele mudar o
            ducking; senao, o da configuracao normal. */
        Ducking read (const juce::File& nvdaFolder = defaultFolder());

        /** O valor de uma chave numa secao de um .ini do NVDA ("" = nao tem). */
        juce::String iniValue (const juce::String& content, const juce::String& section, const juce::String& key);

        /** Frase falada pelo botao Volume do NVDA (Config, secao Audio). */
        juce::String describe (const Ducking&);

        /** Aviso curto para o Shift+F2 ("" quando o NVDA nao abaixa o som). */
        juce::String warning (const Ducking&);
    }
}
