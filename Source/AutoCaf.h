#pragma once

#include "DeckPanel.h"
#include "MixerPanel.h"

namespace cafdj
{
    /** Auto-CAF: mixagem automatica de uma lista de faixas.
        Toca uma faixa num deck, ja deixa a proxima carregada no outro, e alguns segundos
        antes do fim faz a transicao com o crossfader. Depois troca de deck e segue a lista. */
    class AutoCaf
    {
    public:
        AutoCaf (DeckPanel& deckA, DeckPanel& deckB, DeckEngine& engineA, DeckEngine& engineB, MixerPanel& mixer);

        // Lista temporaria
        juce::Array<juce::File> playlist;
        bool created = false;              // o usuario apertou "Criar"

        static constexpr double fadeSeconds = 8.0;

        bool isRunning() const              { return running; }
        int currentTrack() const            { return current; }   // indice na lista (0 = primeira)

        void start();
        void stop (bool speak = true);

        /** Chamado varias vezes por segundo pela janela principal. */
        void update();

    private:
        DeckPanel& panel (int d)            { return d == 0 ? a : b; }
        DeckEngine& engine (int d)          { return d == 0 ? ea : eb; }
        static double sideOf (int d)        { return d == 0 ? -1.0 : 1.0; }

        bool prepareNext();
        void finishFade();
        void announceTrack (int index);

        DeckPanel& a;
        DeckPanel& b;
        DeckEngine& ea;
        DeckEngine& eb;
        MixerPanel& mixer;

        bool running = false;
        bool fading = false;
        int active = 0;                     // deck que esta no ar (0 = A, 1 = B)
        int current = 0;                    // faixa no ar
        int preloaded = -1;                 // faixa ja carregada no outro deck
        double fadeStartMs = 0.0, fadeFrom = 0.0;
    };
}
