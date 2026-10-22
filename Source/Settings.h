#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Configuracoes do usuario, salvas em %APPDATA%\CAF-DJ\CAF-DJ.xml */
    namespace Settings
    {
        void initialise();
        void shutdown();

        /** Pasta onde o "Carregar faixa" comeca. Padrao: a pasta Musicas do Windows. */
        juce::File musicFolder();
        void setMusicFolder (const juce::File& folder);

        /** Mostrar o DJ avatar no mixer. Padrao: sim. */
        bool avatarEnabled();
        void setAvatarEnabled (bool shouldShow);

        /** Ao carregar uma faixa nova, desligar os efeitos do deck. Padrao: nao. */
        bool resetEffectsOnLoad();
        void setResetEffectsOnLoad (bool);

        /** Ao carregar uma faixa nova, zerar o equalizador do deck. Padrao: nao. */
        bool resetEqOnLoad();
        void setResetEqOnLoad (bool);
    }
}
