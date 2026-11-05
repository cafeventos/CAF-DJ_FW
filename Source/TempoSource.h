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

        /** Depois de pular para outro ponto da faixa: esquece o som que estava no meio do caminho. */
        void flush()                            { flushRequested.store (true); }

        /** Quanto do som (em segundos da faixa) ainda esta dentro do SoundTouch: a agulha "de verdade"
            esta esse tanto atras do que foi lido. 0 sem trava. */
        double latencySeconds() const           { return latency.load(); }

        bool isStretching() const               { return keyLock_.load() || semitones_.load() != 0; }

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    private:
        void stretchBlock (const juce::AudioSourceChannelInfo&);

        juce::AudioSource* input;
        juce::ResamplingAudioSource resampler;
        std::unique_ptr<soundtouch::SoundTouch> st;

        std::atomic<double> ratio_ { 1.0 };
        std::atomic<bool> keyLock_ { false }, flushRequested { false };
        std::atomic<int> semitones_ { 0 };
        std::atomic<double> latency { 0.0 };

        double rate = 44100.0, appliedTempo = -1.0, appliedPitch = -1.0;
        bool wasStretching = false;
        juce::AudioBuffer<float> inBuffer;
        std::vector<float> interleavedIn, interleavedOut;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoSource)
    };
}
