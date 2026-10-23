#pragma once

#include <JuceHeader.h>
#include <array>
#include <memory>

namespace soundtouch { class SoundTouch; }

namespace cafdj
{
    /** Sampler de 32 sons (vinhetas, buzinas, efeitos, playbacks para o MC cantar em cima):
        4 paginas de 8, tocados pelos pads da controladora e por Ctrl+1 a Ctrl+8.
        Os sons vem da pasta "Samples" dentro da pasta padrao das musicas.
        - Cada som pode ter o seu lugar escolhido (Config, secao Sampler). Os outros ocupam
          os lugares livres em ordem alfabetica.
        - Ate 10 segundos: o som fica na memoria e toca na hora, sem atraso.
        - Mais longos: tocam direto do disco, como num deck, sem limite de duracao.
        - Tom (sem mudar a velocidade, para acompanhar o cantor) e volume do sampler. */
    class Sampler
    {
    public:
        static constexpr int pageSize = 8;
        static constexpr int pages = 4;
        static constexpr int slots = pageSize * pages;
        static constexpr double memoryLimitSeconds = 10.0;
        static constexpr int maxSemitones = 6;

        Sampler();
        ~Sampler();

        /** Le os sons da pasta (pode ser chamado de novo para atualizar). Devolve quantos carregou. */
        int reload();
        /** Solta os arquivos (o Windows nao deixa renomear um arquivo aberto). Depois, reload(). */
        void releaseFiles();
        juce::File folder() const;

        /** Onde cada arquivo da pasta fica: indice 0 a 31 (vazio = sem som). */
        std::array<juce::File, slots> layout() const;
        /** Os arquivos de audio da pasta, em ordem alfabetica. */
        juce::Array<juce::File> folderFiles() const;

        /** Lugar escolhido pelo usuario para um arquivo (-1 = automatico). */
        static int chosenSlot (const juce::File&);
        /** Escolhe o lugar (-1 = automatico). Se outro som estava la, ele volta para o automatico. */
        static void chooseSlot (const juce::File&, int slot);
        /** "Página 1, pad 3" */
        static juce::String slotName (int slot);

        bool hasSound (int slot) const;
        juce::String nameOf (int slot) const;

        /** Toca (ou recomeca) o som; slot de 0 a 31. */
        void trigger (int slot);
        void stop (int slot);
        bool isPlaying (int slot) const;
        /** Teclado: parado, toca; tocando, para. */
        void toggle (int slot);

        // Paginas: os pads e o Ctrl+1 a Ctrl+8 tocam a pagina atual.
        int page() const                    { return currentPage.load(); }
        int slotForPad (int pad) const      { return page() * pageSize + pad; }
        /** Proxima (+1) ou anterior (-1); devolve o texto falado. */
        juce::String changePage (int direction);

        // Tom e volume do sampler (todos os sons). Devolvem o texto falado.
        juce::String nudgePitch (int direction);
        juce::String resetPitch();
        juce::String nudgeVolume (int direction);
        int pitch() const                   { return semitones.load(); }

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
        juce::String pitchText() const;
        int soundsOnPage (int page) const;

        juce::AudioFormatManager formats;
        juce::TimeSliceThread diskThread { "CAF-DJ sampler" };
        std::array<Slot, slots> sounds;
        juce::SpinLock lock;
        juce::AudioBuffer<float> streamBuffer, mixBuffer;
        std::vector<float> interleaved;

        std::atomic<int> currentPage { 0 };
        std::atomic<int> semitones { 0 };
        std::atomic<float> volume { 0.8f };
        float lastVolume = 0.8f;
        int activePitch = 0;
        bool pitchPrimed = false;
        std::unique_ptr<soundtouch::SoundTouch> pitchShifter;

        int preparedBlock = 512;
        double preparedRate = 0.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Sampler)
    };
}
