#pragma once

#include <JuceHeader.h>
#include <array>

namespace cafdj
{
    /** Sampler de 8 sons (vinhetas, buzinas, efeitos), tocados pelos pads da controladora.
        Os sons vem da pasta "Samples" dentro da pasta padrao das musicas: os 8 primeiros
        arquivos de audio, em ordem alfabetica. Cada som fica na memoria e toca na hora. */
    class Sampler
    {
    public:
        static constexpr int slots = 8;

        Sampler();

        /** Le os sons da pasta (pode ser chamado de novo para atualizar). Devolve quantos carregou. */
        int reload();
        juce::File folder() const;

        bool hasSound (int slot) const;
        juce::String nameOf (int slot) const;

        /** Toca (ou recomeca) o som. */
        void trigger (int slot);
        void stop (int slot);

        /** Chamado no audio: soma os sons que estao tocando nas saidas das caixas. */
        void mixInto (juce::AudioBuffer<float>& out, int start, int numSamples, int channels, double deviceRate);

    private:
        struct Slot
        {
            juce::AudioBuffer<float> audio;
            double rate = 44100.0;
            juce::String name;
            double position = -1.0;     // -1 = parado
        };

        juce::AudioFormatManager formats;
        std::array<Slot, slots> sounds;
        juce::SpinLock lock;
        float gain = 0.8f;
    };
}
