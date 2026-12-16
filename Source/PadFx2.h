#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <limits>

namespace cafdj
{
    /** Os oito efeitos do PAD FX2 da DDJ-FLX4 (0.76, pedido do DJ em 06/12), na ordem dos pads:
        Beatgrid, Pan, Noise, Cut, Crush, Gate, Distortion e Pitch.

        Por enquanto so a FLX4 usa (decisao do DJ); o teclado, a tela do mouse e as outras mesas ficam
        para depois (claude/ideias.md). Por isso eles moram aqui, separados dos efeitos do DeckEffects:
        a lista de la (e o numero de cada efeito) e usada pelo teclado, pela tela e por todas as mesas.

        O knob LEVEL/DEPTH (0 a 1), por efeito:
        - Crush, Distortion, Noise e Gate: quanto efeito (padrao: o meio; Distortion em 0,3).
        - Pan e Cut: a velocidade, em batidas (padrao: o meio).
        - Pitch: quantos semitons, de -6 a +6 (padrao: +3). O som em si e feito pelo TempoSource
          (o mesmo motor do Modo Tom); aqui fica so o numero.
        - Beatgrid: a ordem dos 4 pedacos de cada batida (padrao: 1-2-1-1, o do VirtualDJ).

        Beatgrid, Pan, Cut e Gate seguem o BPM da faixa; sem BPM eles nao ligam (needsBpm). */
    class PadFx2
    {
    public:
        // phonevox (0.81-beta4): pad 6 do modo FX da Inpulse 300 (DJUCED); nao esta nos pads da FLX4.
        enum Effect { beatgrid = 0, pan, noise, cut, crush, gate, distortion, pitch, phonevox, numEffects };

        static juce::String nameOf (Effect);
        static bool needsBpm (Effect e)         { return e == beatgrid || e == pan || e == cut || e == gate; }

        bool isOn (Effect e) const              { return enabled[e].load(); }
        void setOn (Effect e, bool on);
        void allOff();

        void setDepth (Effect e, float d);
        float getDepth (Effect e) const         { return depth[e].load(); }
        /** O que falar quando o knob mexe neste efeito ("1/2 batida", "+3 semitons", "padrao 1-2-1-2");
            vazio = falar a porcentagem, como nos outros efeitos. */
        juce::String valueText (Effect) const;

        // --- O que o knob escolhe (estatico: os testes conferem) ---
        static constexpr int numSpeeds = 5;
        /** Pan e Cut: a duracao de um ciclo, em batidas (knob para a direita = mais rapido). */
        static double cycleBeats (Effect, float depth);
        static int semitonesFor (float depth);
        static constexpr int numPatterns = 5;
        static int patternFor (float depth);
        /** O pedaco da batida (0 a 3, cada um 1/4 de batida) que o Beatgrid toca na posicao "slot". */
        static int patternBeat (int pattern, int slot);
        static juce::String patternName (int pattern);

        /** Semitons do Pitch agora (0 desligado): o TempoSource le daqui. */
        const std::atomic<int>& pitchSemitonesRef() const   { return pitchNow; }

        void prepare (double sampleRate);
        /** O som do deck, depois do EQ; beatSeconds = 0 sem BPM. beatsAtStart: quantas batidas do grid da
            faixa ja passaram no comeco do bloco (NaN sem grid): o Beatgrid comeca na batida seguinte. */
        void process (juce::AudioBuffer<float>&, int start, int n, int channels, double beatSeconds,
                      double beatsAtStart = std::numeric_limits<double>::quiet_NaN());

    private:
        void updatePitch();
        void processBeatgrid (juce::AudioBuffer<float>&, int start, int n, int channels);

        std::atomic<bool> enabled[numEffects] {};
        // Beatgrid em 0 = 1-2-1-1; Pitch em 0,75 = +3 semitons; Distortion em 0,3 (beta2: o meio era forte
        // demais); os outros no meio.
        std::atomic<float> depth[numEffects] { 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.3f, 0.75f, 0.5f };
        std::atomic<int> pitchNow { 0 };

        double sampleRate = 44100.0;
        juce::SmoothedValue<float> wet[numEffects];
        juce::int64 since[numEffects] {};        // amostras desde que ligou (o ritmo comeca no toque)
        bool wasOn[numEffects] {};

        // Beatgrid: a batida que esta tocando, gravada enquanto passa.
        enum GridState { gridOff, gridWaiting, gridRunning };
        juce::AudioBuffer<float> beatBuf;
        GridState gridState = gridOff;
        int gridBeat = 0, gridPos = 0, gridWait = 0;

        // Cut e Gate: o ganho anda um pouquinho (sem estalo).
        float cutGain = 1.0f, gateGain = 1.0f;

        // Distortion: volume acompanhando o original e o filtro do agudo.
        float distGain = 1.0f, distLow[2] { 0.0f, 0.0f };

        // Phonevox: telefone (passa-faixa com o centro escolhido pelo knob) e o volume do original.
        juce::IIRFilter phoneHP[2], phoneLP[2], phonePeak[2];
        float phoneGain = 1.0f;

        juce::AudioBuffer<float> scratch { 2, 1024 };

        // Crush: amostra segurada.
        float crushHeld[2] { 0.0f, 0.0f };
        int crushCount = 0;

        // Noise: ruido que passa por um filtro que sobe.
        juce::Random random;
        juce::IIRFilter noiseFilter[2];
        double noiseRise = 0.0;
        float noisePower[2] { 1.0f / 3.0f, 1.0f / 3.0f };   // energia media do chiado depois do filtro
    };
}
