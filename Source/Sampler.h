#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>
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
        - Tom (sem mudar a velocidade, para acompanhar o cantor) e volume do sampler.
        - Por som: Loop (repete ate parar) e Sync (o som acompanha o BPM da faixa que esta tocando;
          so para sons de ate 10 segundos).
        - Para todos: modo dos pads (Liga e desliga, Segurar, Stutter) e Quantize (o som espera
          a proxima batida da faixa que esta tocando). */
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

        /** Modo dos pads (para todos os sons). */
        enum class Mode { toggle = 0, hold = 1, stutter = 2 };
        static Mode mode();
        static void setMode (Mode);
        static bool quantize();
        static void setQuantize (bool);

        /** Opcoes de cada som, pelo nome do arquivo. */
        static bool loopOf (const juce::File&);
        static void setLoop (const juce::File&, bool);
        static bool syncOf (const juce::File&);
        static void setSync (const juce::File&, bool);
        /** Aplica as opcoes acima aos sons ja carregados (sem reler os arquivos). */
        void refreshOptions();

        /** Pad (ou Ctrl+1 a Ctrl+8) apertado e solto, conforme o modo:
            Liga e desliga: toca e o mesmo pad para. Segurar: toca enquanto estiver apertado.
            Stutter: cada toque recomeca; Shift + pad para (so neste modo). */
        void press (int slot, bool shifted);
        void release (int slot);

        /** Quantize: segundos ate a proxima batida da faixa que esta tocando (-1 = sem batida, toca na hora).
            Quem cria o Sampler preenche (o CAF-DJ usa o grid do deck que esta tocando). */
        std::function<double()> secondsToNextBeat;

        /** Sync: BPM da faixa que esta tocando (0 = nenhuma). Chamado de tempos em tempos pela tela. */
        void updateSync (double masterBpm);
        /** BPM do som (da tag, ou pela duracao: um loop de 1,875 s e 4 batidas a 128). 0 = sem som. */
        double bpmOf (int slot) const;
        /** Duracao do som que vai tocar agora (com o Sync aplicado), em segundos. Para os testes. */
        double playLengthSeconds (int slot) const;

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
            juce::AudioBuffer<float> synced;    // o mesmo som, esticado para o BPM da faixa (Sync)
            double syncedRatio = 1.0;           // andamento do "synced" em relacao ao original
            bool syncBusy = false;              // esticando numa thread separada
            double rate = 44100.0;
            double bpm = 0.0;
            juce::String name, fileName;
            double position = -1.0;             // -1 = parado
            juce::int64 startDelay = 0;         // Quantize: amostras ate comecar
            bool loop = false, sync = false;

            // Som longo, lido do disco aos poucos.
            std::unique_ptr<juce::AudioFormatReaderSource> reader;
            std::unique_ptr<juce::AudioTransportSource> stream;
            bool mono = false;

            bool loaded() const     { return audio.getNumSamples() > 0 || stream != nullptr; }
        };

        void prepareSlot (Slot&);
        void startSound (int slot);
        const juce::AudioBuffer<float>& playBuffer (const Slot& s) const
        {
            return s.sync && s.synced.getNumSamples() > 0 ? s.synced : s.audio;
        }
        juce::int64 quantizeDelaySamples();
        juce::String pitchText() const;
        int soundsOnPage (int page) const;

        juce::AudioFormatManager formats;
        juce::TimeSliceThread diskThread { "CAF-DJ sampler" };
        std::array<Slot, slots> sounds;
        juce::SpinLock lock;
        juce::AudioBuffer<float> streamBuffer, mixBuffer;
        std::vector<float> interleaved;

        std::atomic<int> currentPage { 0 };
        std::atomic<int> generation { 0 };      // muda a cada reload (o Sync esticado de antes nao vale mais)
        juce::ThreadPool syncPool { juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ sampler sync").withNumberOfThreads (1) };
        std::array<juce::int64, slots> streamDelay {};      // Quantize dos sons longos (-1 = nada pendente)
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
