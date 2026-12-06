#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>

namespace soundtouch { class SoundTouch; }

namespace cafdj
{
    /** O andamento do deck (fader de tempo, Sync, empurrar o jog), com ou sem trava de tom.
        - Sem trava e sem mudar o tom: como um toca-discos (mais rapido = mais agudo), pelo
          reamostrador do JUCE, que e leve e sem atraso.
        - Com trava de tom (key lock) ou com o tom mudado (Modo Tom): pelo SoundTouch, que estica ou
          encolhe o som sem mudar a afinacao (e muda o tom sem mudar a velocidade).
        Os ajustes vem da janela; o audio os aplica no comeco de cada bloco. */
    class TempoSource : public juce::AudioSource
    {
    public:
        explicit TempoSource (juce::AudioSource* input);
        ~TempoSource() override;

        /** Velocidade: 1 = original, 1,05 = 5% mais rapido. */
        void setRatio (double ratio)            { ratio_.store (ratio); }
        void setKeyLock (bool on)               { keyLock_.store (on); }
        bool keyLock() const                    { return keyLock_.load(); }
        /** Tom em semitons, a partir do original (-12 a +12). */
        void setSemitones (int s)               { semitones_.store (juce::jlimit (-12, 12, s)); }
        int semitones() const                   { return semitones_.load(); }
        /** Semitons a mais do efeito Pitch do PAD FX2 (0.76): somam com o Modo Tom so no som; o tom
            falado da faixa continua o do Modo Tom. */
        void setEffectSemitones (const std::atomic<int>* s) { effectSemitones = s; }
        int totalSemitones() const              { return juce::jlimit (-12, 12, semitones_.load() + (effectSemitones != nullptr ? effectSemitones->load() : 0)); }

        /** Depois de pular para outro ponto da faixa: esquece o som que estava no meio do caminho. */
        /** Limpa o som guardado no proximo bloco. O atraso ja vale 0 agora (0.74-alpha3): o que estava
            guardado nao vai ser ouvido. Ate a alpha2, logo depois do Play com Key Lock, a agulha parecia
            uns 55 ms atras ate o primeiro bloco de audio (o atraso do silencio guardado com o deck parado). */
        void flush()                            { flushRequested.store (true); latency.store (0.0); }

        /** Quanto do som (em segundos da faixa) ainda esta dentro do SoundTouch: a agulha "de verdade"
            esta esse tanto atras do que foi lido. 0 sem trava. */
        double latencySeconds() const           { return latency.load(); }

        bool isStretching() const               { return keyLock_.load() || totalSemitones() != 0; }

        /** Freada (como desligar o motor do toca-discos): a velocidade cai ate parar em "seconds",
            o tom caindo junto, e o som some no fim. */
        void startBrake (double seconds)        { soltarTransporte.store (false); brakeSeconds.store (juce::jmax (0.1, seconds)); brakeRequested.store (true); }
        bool isBraking() const                  { return braking.load() || brakeRequested.load(); }
        /** A freada chegou ao fim (o deck ja pode parar de verdade). */
        bool brakeFinished() const              { return brakeDone.load(); }
        /** Depois de parar o deck: volta a velocidade normal para o proximo Play. */
        void resetBrake()                       { brakeCancel.store (true); braking.store (false); brakeDone.store (false); soltarTransporte.store (false); }

        /** Chamar ANTES de parar o transporte no fim da freada (beta4). Com a freada no fim, este
            estagio so devolve silencio e nao pede mais som ao leitor; o AudioTransportSource::stop()
            do JUCE espera o audio pedir um bloco para confirmar a parada, e esperava a toa ate
            500 x 2 ms: a janela parava 1,2 a 1,4 s depois de cada Freada (Ctrl/Alt+8) e no Q logo
            depois dela (lentidao.txt de 01/12 e de novembro). Com isto, o leitor recebe o pedido
            (ja parado, ele so confirma e devolve silencio). */
        void deixaOTransporteParar()            { soltarTransporte.store (true); }

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    private:
        void stretchBlock (const juce::AudioSourceChannelInfo&, bool keepSettings = false);
        void brakeBlock (const juce::AudioSourceChannelInfo&, double brake);
        /** Limpa o SoundTouch e zera a contagem do que entrou e saiu (so a thread de audio). */
        void clearStretch();

        juce::AudioSource* input;
        juce::ResamplingAudioSource resampler;
        std::unique_ptr<soundtouch::SoundTouch> st;

        std::atomic<double> ratio_ { 1.0 };
        std::atomic<bool> keyLock_ { false }, flushRequested { false };
        const std::atomic<int>* effectSemitones = nullptr;
        std::atomic<int> semitones_ { 0 };
        std::atomic<double> latency { 0.0 };
        std::atomic<double> brakeSeconds { 1.2 };
        std::atomic<bool> brakeRequested { false }, brakeCancel { false }, braking { false }, brakeDone { false };
        std::atomic<bool> soltarTransporte { false };
        double brakeMul = 1.0;      // so a thread de audio
        float lastBrakeGain = 1.0f;
        bool discardBlock = false;  // so a thread de audio: o bloco depois de cancelar a freada sai mudo

        /** Velocidade da freada neste bloco (1 = normal) e o volume do fim dela. */
        double advanceBrake (int n, float& gainFrom, float& gainTo);

        double rate = 44100.0, appliedTempo = -1.0, appliedPitch = -1.0;
        bool wasStretching = false;
        double fedFrames = 0.0, playedFrames = 0.0;   // so a thread de audio: entrou e saiu do SoundTouch desde a limpeza
        juce::AudioBuffer<float> inBuffer;
        std::vector<float> interleavedIn, interleavedOut;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoSource)
    };
}
