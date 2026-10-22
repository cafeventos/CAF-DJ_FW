#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Efeitos de um deck, no estilo das unidades de efeito do Mixxx:
        - Filtro: abafa a musica (passa-baixa), como um "filtro de DJ".
        - Eco: repete o som; ao desligar, as repeticoes continuam sumindo aos poucos (bom para saidas de faixa).
        - Reverb: ambiencia de salao; ao desligar, a cauda tambem some aos poucos.
        Ligar e desligar e suave, sem estalos. */
    class DeckEffects : public juce::AudioSource
    {
    public:
        enum Effect { filter = 0, echo, reverb, numEffects };

        explicit DeckEffects (juce::AudioSource& input);

        /** Liga ou desliga o efeito e devolve o novo estado. Pode ser chamado da interface. */
        bool toggle (Effect);
        bool isOn (Effect e) const              { return enabled[e].load(); }
        void setOn (Effect e, bool on)          { enabled[e].store (on); }

        static juce::String nameOf (Effect);

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    private:
        juce::AudioSource& source;
        std::atomic<bool> enabled[numEffects] {};

        double sampleRate = 44100.0;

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

        juce::AudioBuffer<float> scratch;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckEffects)
    };
}
