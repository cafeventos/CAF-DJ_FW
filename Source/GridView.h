#pragma once

#include "DeckEngine.h"

namespace cafdj
{
    /** Grid da faixa com zoom: alguns segundos em volta da agulha, com uma linha em cada batida
        e uma linha mais forte (com o numero do compasso) no 1 de cada compasso.
        Para quem enxerga acompanhar o que o DJ cego ajusta no modo Grid. O NVDA ignora (tudo e falado). */
    class GridView : public juce::Component
    {
    public:
        struct Colours { juce::Colour background, wave, beat, downbeat, playhead; };

        GridView (DeckEngine& engine, juce::AudioThumbnail& thumbnail, const Colours& colours);

        /** Segundos da faixa mostrados de uma ponta a outra. */
        static constexpr double spanSeconds = 8.0;

        /** Batida (indice a partir da ancora) e compasso de uma posicao; para a tela e para a fala. */
        struct Position { juce::int64 beatIndex = 0; int bar = 0, beatInBar = 0; };
        static Position positionOf (const TrackBeats&, double seconds);

        void paint (juce::Graphics&) override;

        /** Quantas vezes a forma de onda foi desenhada de novo na imagem guardada (para os testes). */
        int ondaRefeita() const     { return vezesRefeita; }

    private:
        DeckEngine& engine;
        juce::AudioThumbnail& thumbnail;
        Colours colours;

        // A forma de onda guardada numa imagem (beta3). Na beta2 ela era desenhada inteira 16 vezes por
        // segundo, em duas faixas da largura da janela, e o driver da placa de video do computador do
        // DJ travou a janela ate 20 s seguidos (01/12). Agora ela e desenhada uma vez, cobrindo o triplo
        // do trecho que aparece, e a cada quadro a imagem so desliza; desenha de novo quando a musica
        // chega perto da ponta da imagem, quando o tamanho muda ou quando a onda termina de ser lida.
        juce::Image onda;
        double ondaDe = 0.0, ondaAte = 0.0;     // segundos da faixa que a imagem cobre
        double ondaPorSegundo = 0.0;            // pixels por segundo da imagem
        double ondaEscala = 1.0;                // a imagem esticada (densidade limitada a da onda guardada)
        juce::int64 ondaAmostras = -1;          // o quanto da onda ja estava lida quando foi desenhada
        double ondaDuracao = -1.0;              // a duracao da faixa (faixa nova = desenha na hora)
        double ondaFeitaEm = 0.0;
        int vezesRefeita = 0;
        void refazOnda (juce::Rectangle<int> area, double centro);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GridView)
    };
}
