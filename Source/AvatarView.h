#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Nivel de som que sai para as caixas, medido no audio e lido pela animacao. */
    struct AudioMeter
    {
        std::atomic<float> level { 0.0f };
    };

    /** O DJ do CAF-DJ: um DJ negro de oculos escuros com armacao rosa, operando o mixer.
        Ele balanca a cabeca e mexe as maos no ritmo do som que esta tocando.
        Desenho leve, sem placa de video. O NVDA ignora este componente.
        Pode ser desligado em Config, guia Aparencia. */
    class AvatarView : public juce::Component,
                       private juce::Timer
    {
    public:
        explicit AvatarView (const AudioMeter& meter);

        void paint (juce::Graphics&) override;

    private:
        void timerCallback() override;
        void drawDj (juce::Graphics&);

        const AudioMeter& meter;

        float average = 0.0f;     // nivel medio (lento)
        float energy = 0.0f;      // quanto a musica esta "forte" agora
        float bounce = 0.0f;      // pulo da cabeca a cada batida
        float phase = 0.0f;       // balanco continuo
        int beatCount = 0;        // alterna a mao que sobe
        double lastBeatMs = 0.0;
        bool enabled = true;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AvatarView)
    };
}
