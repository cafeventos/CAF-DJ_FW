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
        /** Cue no deck que esta tocando desliga o Auto-CAF. Desmarcado: o Cue fica bloqueado
            durante o Auto-CAF, para nao parar a musica por engano. Padrao: sim. */
        bool autoCafCueStops();
        void setAutoCafCueStops (bool);

        /** Falar o que for mexido na controladora. Padrao: sim. */
        bool controllerSpeech();
        void setControllerSpeech (bool);

        // Avisos falados opcionais (secao Controladora). Padrao: todos ligados.
        bool speakTrackEnd();          void setSpeakTrackEnd (bool);         // "a faixa terminou"
        bool speakThirtySeconds();     void setSpeakThirtySeconds (bool);    // "faltam 30 segundos"
        bool speakBpmNotices();        void setSpeakBpmNotices (bool);       // BPM detectado depois de carregar, ou nao detectado
        bool speakLoopInOut();         void setSpeakLoopInOut (bool);        // "Loop In A", "Loop A, 2 segundos"

        /** Inverter o fader de tempo da Numark, da Hercules e dos mapeamentos do usuario. Padrao: nao. */
        bool controllerTempoInverted();
        void setControllerTempoInverted (bool);

        // --- Sampler ---
        /** Lugares escolhidos para os sons ("arquivo<TAB>lugar" por linha). */
        juce::String samplerPads();
        void setSamplerPads (const juce::String&);
        /** Volume do sampler, 0 a 1. Padrao: 0,8. */
        float samplerVolume();
        void setSamplerVolume (float);

        // --- Saidas da placa ---
        /** Par de saidas do master e dos fones: 0 = canais 1 e 2, 1 = canais 3 e 4, e assim por diante.
            Padrao: master 1 e 2, fones 3 e 4. */
        int masterPair();
        void setMasterPair (int);
        int phonesPair();
        void setPhonesPair (int);
        /** Os mesmos valores, para ler na thread de audio sem travar. */
        int masterPairNow();
        int phonesPairNow();

        juce::File autoCafLastFolder();
        void setAutoCafLastFolder (const juce::File&);
    }
}
