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

        // --- Auto-CAF ---
        /** Segundos de transicao entre faixas. 0 = cada faixa toca inteira, sem sobrepor. Padrao: 3. */
        int autoCafFadeSeconds();
        void setAutoCafFadeSeconds (int);

        /** Ordem aleatoria marcada por padrao na tela de criacao da lista. Padrao: nao. */
        bool autoCafShuffle();
        void setAutoCafShuffle (bool);

        /** Recomecar a lista (embaralhada de novo) quando ela terminar. Padrao: nao. */
        bool autoCafRepeat();
        void setAutoCafRepeat (bool);

        /** Abrir o Explorer do Auto-CAF na ultima pasta usada. Padrao: sim. */
        bool autoCafRememberFolder();
        void setAutoCafRememberFolder (bool);
        juce::File autoCafLastFolder();
        void setAutoCafLastFolder (const juce::File&);
    }
}
