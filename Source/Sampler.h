#pragma once

#include <JuceHeader.h>
#include <array>

namespace cafdj
{
    /** Sampler de 8 sons (vinhetas, buzinas, efeitos, playbacks), tocados pelos pads da controladora.
        Os sons vem da pasta "Samples" dentro da pasta padrao das musicas: os 8 primeiros
        arquivos de audio, em ordem alfabetica.
        - Ate 30 segundos: o som fica na memoria e toca na hora, sem atraso.
        - Mais longos (playbacks para o MC cantar em cima): tocam direto do disco, como num deck,
          sem limite de duracao. */
    class Sampler
    {
    public:
        static constexpr int slots = 8;
        static constexpr double memoryLimitSeconds = 30.0;

        Sampler();
        ~Sampler();

        /** Le os sons da pasta (pode ser chamado de novo para atualizar). Devolve quantos carregou. */
        int reload();
        /** Solta os arquivos (o Windows nao deixa renomear um arquivo aberto). Depois, reload(). */
        void releaseFiles();
        juce::File folder() const;

        bool hasSound (int slot) const;
        juce::String nameOf (int slot) const;

        /** Toca (ou recomeca) o som. */
        void trigger (int slot);
        void stop (int slot);
        bool isPlaying (int slot) const;
        /** Teclado (Ctrl+1 a Ctrl+8): parado, toca; tocando, para. */
        void toggle (int slot);

        /** Os arquivos de audio da pasta Samples, na ordem dos pads. */
        juce::Array<juce::File> folderFiles() const;

        /** O sampler em uso (para a secao Sampler do Config). */
        static Sampler* current();

        /** Chamados pelo audio. */
        void prepareToPlay (int blockSize, double sampleRate);
        void mixInto (juce::AudioBuffer<float>& out, int start, int numSamples, int channels, double deviceRate);

    private:
        struct Slot
        {
            juce::AudioBuffer<float> audio;     // som curto, na memoria
            double rate = 44100.0;
            juce::String name;
            double position = -1.0;             // -1 = parado

            // Som longo, lido do disco aos poucos.
            std::unique_ptr<juce::AudioFormatReaderSource> reader;
            std::unique_ptr<juce::AudioTransportSource> stream;
            bool mono = false;

            bool loaded() const     { return audio.getNumSamples() > 0 || stream != nullptr; }
        };

        void prepareSlot (Slot&);

        juce::AudioFormatManager formats;
        juce::TimeSliceThread diskThread { "CAF-DJ sampler" };
        std::array<Slot, slots> sounds;
        juce::SpinLock lock;
        juce::AudioBuffer<float> streamBuffer;
        float gain = 0.8f;
        int preparedBlock = 512;
        double preparedRate = 0.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Sampler)
    };
}
