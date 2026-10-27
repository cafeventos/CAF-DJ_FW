#pragma once

#include "DeckEngine.h"

namespace cafdj
{
    /** Forma de onda da faixa inteira, para quem tem baixa visao.
        Desenho simples (sem placa de video), com a posicao atual e o ponto de cue.
        Clicar ou arrastar com o mouse muda a posicao da faixa.
        O NVDA ignora este componente: as mesmas informacoes ja sao faladas. */
    class WaveformView : public juce::Component,
                         private juce::ChangeListener
    {
    public:
        struct Colours
        {
            juce::Colour background, wave, playhead, cue;
        };

        WaveformView (DeckEngine& engine, const Colours& colours);
        ~WaveformView() override;

        void setFile (const juce::File& file);
        void clear()            { thumbnail.clear(); repaint(); }
        /** O mesmo desenho da faixa, para o grid com zoom. */
        juce::AudioThumbnail& getThumbnail()    { return thumbnail; }

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override  { repaint(); }
        void seekTo (float x);

        DeckEngine& engine;
        Colours colours;
        juce::AudioThumbnailCache cache { 4 };
        juce::AudioThumbnail thumbnail;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
    };
}
