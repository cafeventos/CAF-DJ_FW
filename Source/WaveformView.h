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

        /** Chamado 16 vezes por segundo pela tela. Desenha so o que mexeu: se nada mudou, nao
            desenha nada, e se foi so a agulha andando, redesenha a tira dela e mais nada.

            Antes isto era um repaint() inteiro, nos dois decks, 16 vezes por segundo: a onda da
            faixa era desenhada de novo mesmo com o deck parado. No Windows cada desenho desses
            atravessa o Direct2D e o driver da placa de video, e foi la dentro que a janela
            travou duas vezes nos registros do DJ.

            Devolve o que foi feito, para os testes conseguirem conferir. */
        enum class Desenho { nada, tira, tudo };
        Desenho refreshPlayhead();

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override  { repaint(); }
        void seekTo (float x);

        /** O que esta desenhado agora, para saber se mudou alguma coisa. */
        struct Visivel
        {
            int playX = -1, cueX = -1, loopX1 = -1, loopX2 = -1;
            bool loopOn = false;
            juce::uint32 hotCues = 0;
            juce::int64 memorias = 0;           // soma das posicoes das memory cues (muda quando a lista muda)
            double length = 0.0;

            bool mesmoFundo (const Visivel& o) const
            {
                return cueX == o.cueX && loopX1 == o.loopX1 && loopX2 == o.loopX2
                    && loopOn == o.loopOn && hotCues == o.hotCues && memorias == o.memorias && length == o.length;
            }
        };

        Visivel agora() const;

        Visivel desenhado;
        DeckEngine& engine;
        Colours colours;
        juce::AudioThumbnailCache cache { 4 };
        juce::AudioThumbnail thumbnail;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
    };
}
