#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Processamento de som de um deck, no estilo do Mixxx:

        Equalizador de 3 bandas (grave, medio, agudo), com corte total no fim da escala.

        Efeitos:
        - Filtro: abafa a musica (passa-baixa), como um "filtro de DJ".
        - Eco: repete o som; ao desligar, as repeticoes continuam sumindo aos poucos.
        - Reverb: ambiencia de salao; ao desligar, a cauda tambem some aos poucos.

        Backspin: toca para tras o que acabou de tocar, como quando o DJ gira o vinil
        ao contrario com a mao, e para sozinho.

        Ligar, desligar e mudar o EQ e suave, sem estalos. */
    class DeckEffects : public juce::AudioSource
    {
    public:
        enum Effect { filter = 0, echo, reverb, numEffects };
        enum Band   { high = 0, mid, low, numBands };

        explicit DeckEffects (juce::AudioSource& input);

        // --- Efeitos ---
        /** Liga ou desliga o efeito e devolve o novo estado. */
        bool toggle (Effect);
        bool isOn (Effect e) const              { return enabled[e].load(); }
        void setOn (Effect e, bool on)          { enabled[e].store (on); }
        void allEffectsOff();
        static juce::String nameOf (Effect);

        /** Intensidade de cada efeito, de 0 a 1 (knob LEVEL/DEPTH do Beat FX). Padrao: 1. */
        void setDepth (Effect e, float d)       { depth[e].store (juce::jlimit (0.0f, 1.0f, d)); }
        float getDepth (Effect e) const         { return depth[e].load(); }

        /** Tempo do Eco: 125, 250, 375, 500, 750 ou 1000 ms (BEAT esquerda e direita). */
        juce::String nudgeEchoTime (int direction);

        // --- Equalizador ---
        /** Muda o EQ um passo para baixo (-1) ou para cima (+1); devolve o texto do novo valor. */
        juce::String nudgeEq (Band, int direction);
        /** Knob da controladora, de 0 (corte) a 1 (+6 dB); 0,5 = 0 dB. Devolve o texto falado. */
        juce::String setEqKnob (Band, double value01);
        /** Knob de filtro da controladora, de -1 (abafa) a +1 (afina); 0 = desligado. */
        juce::String setFilterKnob (double value);
        juce::String eqText (Band) const;
        bool isEqFlat() const;
        void resetEq();
        static juce::String nameOf (Band);

        // --- Backspin ---
        static constexpr double backspinSeconds = 1.0;   // era 1,5 s, depois 1,1 s
        /** Comeca o backspin. Devolve quantos segundos da faixa ele "volta". */
        double startBackspin (double tempoRatio);
        bool isBackspinning() const             { return backspinActive.load(); }
        /** Para o diagnostico: o dB de cada banda do EQ e a posicao do filtro (-1 a +1, 0 = desligado). */
        float getEqDb (Band b) const            { return eqDb[b].load(); }
        float getFilterSweep() const            { return sweep.load(); }

        /** Zera a memoria dos filtros, do eco e do reverb (usado se aparecer um valor invalido no som). */
        void resetState();

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    private:
        void processEq (juce::AudioBuffer<float>&, int start, int n, int channels);
        void processBackspin (juce::AudioBuffer<float>&, int start, int n, int channels);
        void recordHistory (const juce::AudioBuffer<float>&, int start, int n, int channels);
        static float gainForDb (float db);
        static constexpr float killDb = -100.0f;
        static constexpr int numSteps = 10;
        static constexpr float steps[numSteps] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f, -24.0f, killDb };

        juce::AudioSource& source;
        std::atomic<bool> enabled[numEffects] {};
        std::atomic<float> depth[numEffects] { 1.0f, 1.0f, 1.0f };
        std::atomic<int> echoMs { 375 };
        static constexpr int numEchoSteps = 6;
        static const int echoSteps[numEchoSteps];

        double sampleRate = 44100.0;

        // Equalizador com crossover Linkwitz-Riley de 4a ordem (como em mixers profissionais):
        // grave ate 250 Hz, medio de 250 Hz a 4 kHz, agudo acima de 4 kHz.
        std::atomic<float> eqDb[numBands] {};   // dB de cada banda; killDb = corte total

        // Knob de filtro da controladora
        std::atomic<float> sweep { 0.0f };
        juce::IIRFilter sweepFilter[2];
        bool sweepActive = false, sweepWasLowPass = true;

        /** Dois filtros de 2a ordem em sequencia = filtro Linkwitz-Riley de 4a ordem. */
        struct LR4
        {
            juce::IIRFilter a, b;
            void set (const juce::IIRCoefficients& c)   { a.setCoefficients (c); b.setCoefficients (c); a.reset(); b.reset(); }
            float process (float x)                     { return b.processSingleSampleRaw (a.processSingleSampleRaw (x)); }
        };

        LR4 lowLP[2], lowHP[2], highLP[2], highHP[2], alignLP[2], alignHP[2];
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> eqGain[numBands];

        // Filtro
        juce::IIRFilter lowPass[2];
        juce::SmoothedValue<float> filterMix;

        // Eco
        juce::AudioBuffer<float> delayBuffer;
        int delayWrite = 0, delaySamples = 0;
        juce::SmoothedValue<float> echoSend;

        // Reverb
        juce::Reverb reverbFx;
        juce::SmoothedValue<float> reverbSend;

        // Backspin: guarda os ultimos segundos tocados para poder toca-los ao contrario.
        juce::AudioBuffer<float> history;
        int historyWrite = 0;
        std::atomic<bool> backspinRequested { false }, backspinActive { false };
        double spinReadPos = 0.0;
        int spinSample = 0, spinLength = 0;
        float spinPeakSpeed = 3.6f;   // giro inicial mais forte (era 3,0)
        float spinSmooth[2] = { 0.0f, 0.0f };

        juce::AudioBuffer<float> scratch, bands;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckEffects)
    };
}
