#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** "Apertei Play e nao ouco nada" (0.78-beta2, decisao do DJ de 10/12). Um deck toca, mas nenhum
        som chega as caixas: o crossfader esta do outro lado, o volume do canal ou o master estao
        zerados. Depois de alguns segundos assim, fala o motivo uma vez. Caso real (09/12): o voluntario
        da Platinum FX tocou o deck A com o crossfader todo do lado do B e achou que o CAF-DJ estava mudo.

        Nao fala: com o deck na pre-escuta (o DJ esta preparando a proxima no fone), com o Auto-CAF
        ligado (ele cuida do crossfader) ou com algum deck chegando as caixas (o publico ouve algo). */
    class AvisoSemSom
    {
    public:
        struct Deck
        {
            bool tocando = false;
            bool fone = false;          // pre-escuta ligada
            float volume = 1.0f;        // fader do canal, 0 a 1
            float crossfader = 1.0f;    // ganho do crossfader para este deck, 0 a 1
        };

        /** Chamar algumas vezes por segundo, na thread da janela. Devolve o que falar (ou vazio). */
        juce::String verificar (const Deck& a, const Deck& b, float master, bool autoCaf, double agoraSegundos);

        /** A placa de som e a do Voicemeeter (precisa do programa aberto para o som sair)? */
        static bool placaDoVoicemeeter (const juce::String& nomeDaPlaca);

        static constexpr double espera = 3.0;       // segundos tocando sem som antes de falar

    private:
        double desde[2] { -1.0, -1.0 };
        bool avisado[2] { false, false };

        void esquece (int d)        { desde[d] = -1.0; avisado[d] = false; }
    };
}
