#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Nivel de som que sai para as caixas, medido no audio e lido pela animacao. */
    struct AudioMeter
    {
        std::atomic<float> level { 0.0f };
        /** O nivel de cada deck (0 = A, 1 = B), para os medidores do mixer (beta2). */
        std::atomic<float> deck[2] { 0.0f, 0.0f };
        /** Conta as transicoes do DJ (a outra faixa assumiu o som): o avatar comemora. */
        std::atomic<int> transitions { 0 };
    };

    /** O DJ do CAF-DJ, operando o mixer. Dois personagens (Config, secao Aparencia):
        - DJ de oculos rosa: um DJ negro de oculos escuros com armacao rosa;
        - DJ Anderson Farias: desenho inspirado no idealizador do CAF-DJ (camisa azul, fone prata).
          Depois de cada transicao (e de vez em quando, com a musica animada), ele comemora levantando
          o fone, ora na mao direita, ora na esquerda, no ritmo das batidas.
        Eles balancam a cabeca e mexem as maos no ritmo do som que esta tocando.
        Desenho leve, sem placa de video. O NVDA ignora este componente.
        Pode ser desligado em Config, guia Aparencia. */
    class AvatarView : public juce::Component,
                       private juce::Timer
    {
    public:
        explicit AvatarView (const AudioMeter& meter);

        void paint (juce::Graphics&) override;

        /** Para os testes e a previa: desenha um personagem numa pose fixa (-1 = normal).
            pose 0 = fone na cabeca, 1 = fone na mao direita, 2 = fone na mao esquerda. */
        void setPreview (int style, int pose)   { previewStyle = style; previewPose = pose; repaint(); }
        /** Pose do DJ Anderson agora (0, 1 ou 2). */
        int currentPose() const;

    private:
        void timerCallback() override;
        void drawDj (juce::Graphics&);
        void drawAnderson (juce::Graphics&, int pose);

        const AudioMeter& meter;

        float average = 0.0f;     // nivel medio (lento)
        float energy = 0.0f;      // quanto a musica esta "forte" agora
        float bounce = 0.0f;      // pulo da cabeca a cada batida
        float phase = 0.0f;       // balanco continuo
        int beatCount = 0;        // alterna a mao que sobe
        double lastBeatMs = 0.0;
        bool enabled = true;
        int style = 0;
        int previewStyle = -1, previewPose = -1;
        int seenTransitions = 0;
        int celebrateBeats = 0;     // batidas de comemoracao que faltam
        int calmBeats = 0;          // batidas fortes seguidas desde a ultima comemoracao

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AvatarView)
    };
}
