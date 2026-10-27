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

    private:
        DeckEngine& engine;
        juce::AudioThumbnail& thumbnail;
        Colours colours;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GridView)
    };
}
