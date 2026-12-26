#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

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
        /** O mesmo, numa thread (0.81, abertura): le os arquivos fora da janela e so troca os sons na
            janela, quando termina. pronto recebe quantos carregou (na janela). Antes, a fazer na thread
            (ex.: instalar os sons que vem com o CAF-DJ). */
        void reloadEmSegundoPlano (std::function<void()> antes, std::function<void (int)> pronto);
        /** Solta os arquivos (o Windows nao deixa renomear um arquivo aberto). Depois, reload(). */
        void releaseFiles();
        juce::File folder() const;

        /** Pastas dentro de Samples: "User" (os sons que o DJ carrega) e "CAF-DJ" (os que vem com o programa).
            Assim, um banco novo de sons distribuido no futuro nunca cai em cima dos sons do DJ. */
        juce::File userFolder() const       { return folder().getChildFile ("User"); }
        juce::File kitFolder() const        { return folder().getChildFile ("CAF-DJ"); }

        /** Ao abrir: os sons que vem com o CAF-DJ (pasta "Samples CAF-DJ" ao lado do programa) vao para
            Samples\CAF-DJ; cada um so e copiado uma vez (o que o DJ apagou nao volta) e nunca por cima de
            nada. Sons soltos em Samples (versoes antigas) vao para User (ou CAF-DJ, se forem do programa).
            Devolve quantos copiou. */
        static int installBundled (const juce::File& bundled, const juce::File& target);
        /** Uma vez: copia os sons de uma pasta Samples antiga (a da pasta padrao da Biblioteca, das
            versoes anteriores) para a nova. Devolve quantos copiou. */
        static int adoptOld (const juce::File& old, const juce::File& target);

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

        /** Modo dos pads. Liga e desliga, Segurar, Stutter (cada toque recomeca) e Toca a cada toque
            (cada toque soa inteiro e pode se sobrepor ao toque anterior do mesmo pad: bom para bateria). */
        enum class Mode { toggle = 0, hold = 1, stutter = 2, oneShot = 3 };
        /** Modo do grupo 1 (compatibilidade); setMode muda todos os grupos. */
        static Mode mode();
        static void setMode (Mode);

        // ---- Grupos: cada linha de 4 pads (pads 1 a 4, 5 a 8...) e um grupo, como numa MPC. ----
        static constexpr int groups = 4;
        static int groupOf (int slot)               { return (slot / 4) % groups; }
        /** "Grupo 1 (pads 1 a 4)" */
        static juce::String groupName (int group);
        static Mode modeOf (int slot)               { return groupMode (groupOf (slot)); }
        static Mode groupMode (int group);
        static void setGroupMode (int group, Mode);
        /** Corte: um pad que toca cala os outros da mesma linha (nenhum, todos, ou so os sons marcados). */
        enum class Choke { none = 0, all = 1, marked = 2 };
        static Choke groupChoke (int group);
        static void setGroupChoke (int group, Choke);
        static bool chokeOf (const juce::File&);
        /** Copia do som na mesma pasta ("Sirene (2).wav"), com as mesmas opcoes: o mesmo som em outro
            lugar (outro banco). Devolve a copia (ou nada, se nao deu). */
        static juce::File duplicate (const juce::File&);
        static void setChoke (const juce::File&, bool);
        float groupVolume (int group) const         { return groupVolumes[(size_t) juce::jlimit (0, groups - 1, group)].load(); }
        void setGroupVolume (int group, float volume);
        /** Volume do grupo em passos de 10%; devolve "Grupo 1, 80%". */
        juce::String nudgeGroupVolume (int group, int direction);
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
        /** Quantas vozes do pad estao soando (o toque atual mais as caudas do "Toca a cada toque"). Para os testes. */
        int voicesOf (int slot) const;
        /** Teclado: parado, toca; tocando, para. */
        void toggle (int slot);

        // Paginas: os pads e o Ctrl+1 a Ctrl+8 tocam a pagina atual.
        int page() const                    { return currentPage.load(); }
        /** pad 0 a 7: pagina atual (teclado e Deck A). 8 a 15: pads do Deck B da FLX4 e da DDJ-400:
            com "16 pads", a pagina seguinte; sem, a pagina propria do Deck B (cada deck troca a sua). */
        int slotForPad (int pad) const;
        int deckBPage() const               { return deckBPageIndex.load(); }
        /** Sem "16 pads": troca so a pagina dos pads do Deck B; devolve o texto falado. */
        juce::String changeDeckBPage (int direction);
        /** Proxima (+1) ou anterior (-1); devolve o texto falado. */
        /** Troca de pagina e diz a pagina que os pads tocam. viewOffset: com "16 pads", os pads do
            Deck B tocam a pagina seguinte (1); o aviso fala a pagina deles. */
        juce::String changePage (int direction, int viewOffset = 0);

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
            bool loop = false, sync = false, choke = false;
            int fade = 0;                       // corte: amostras ate calar (0 = sem corte)

            // Som longo, lido do disco aos poucos.
            std::unique_ptr<juce::AudioFormatReaderSource> reader;
            std::unique_ptr<juce::AudioTransportSource> stream;
            bool mono = false;

            bool loaded() const     { return audio.getNumSamples() > 0 || stream != nullptr; }
        };

        void prepareSlot (Slot&);
        std::array<Slot, slots> carrega();               // le os arquivos (qualquer thread)
        int instala (std::array<Slot, slots>& fresh);    // troca os sons (janela); fresh fica com os velhos
        std::thread carregador;
        std::shared_ptr<std::atomic<bool>> vivo = std::make_shared<std::atomic<bool>> (true);
        std::mutex pendenteTrava;
        std::shared_ptr<std::array<Slot, slots>> pendente;      // carregados, esperando a janela
        void startSound (int slot);
        const juce::AudioBuffer<float>& playBuffer (const Slot& s) const
        {
            return s.sync && s.synced.getNumSamples() > 0 ? s.synced : s.audio;
        }
        juce::int64 quantizeDelaySamples();
        void applyChoke (int slot);
        /** Cala o som com um fade bem curto (sem estalo). */
        void fadeOut (int slot);
        /** Toca um trecho de um som da memoria; devolve false quando o som acabou. */
        bool renderMemory (const juce::AudioBuffer<float>& audio, double rate, double& position, juce::int64& startDelay,
                           bool loop, int& fade, float gain0, float gain1, int n, double deviceRate);
        int fadeLength() const              { return juce::jmax (1, (int) (preparedRate * 0.006)); }

        // Toca a cada toque: o som anterior do mesmo pad continua ate o fim, como uma "cauda".
        struct Tail { int slot = -1; double position = -1.0; int fade = 0; };
        std::array<Tail, 24> tails;
        std::array<std::atomic<float>, groups> groupVolumes;
        float lastGroupVolumes[groups] = { 1.0f, 1.0f, 1.0f, 1.0f };
        juce::String pitchText() const;
        int soundsOnPage (int page) const;

        juce::AudioFormatManager formats;
        juce::TimeSliceThread diskThread { "CAF-DJ sampler" };
        std::array<Slot, slots> sounds;
        // 0.82-beta5 (voluntario da RMX 2, 24/12): era um SpinLock. Com todos os grupos em Stutter + Corte, o
        // primeiro toque num pad travou a janela duas vezes, girando na espera desta trava (pilha: press ->
        // startSound -> applyChoke -> fadeOut). Quem espera um SpinLock no Windows fica girando e cedendo so
        // para threads de prioridade igual ou maior: num notebook de 2 nucleos, a thread que segurava a trava
        // podia nao voltar a rodar. A CriticalSection dorme de verdade enquanto espera (e aceita a mesma
        // thread de novo). O audio continua so tentando (ScopedTryLock): nunca espera.
        juce::CriticalSection lock;
        juce::AudioBuffer<float> streamBuffer, mixBuffer;
        std::vector<float> interleaved;

        std::atomic<int> currentPage { 0 };

        std::atomic<int> deckBPageIndex { 0 };     // pagina dos pads do Deck B sem "16 pads"
        std::atomic<int> generation { 0 };      // muda a cada reload (o Sync esticado de antes nao vale mais)
        juce::ThreadPool syncPool { juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ sampler sync").withNumberOfThreads (1) };
        std::array<juce::int64, slots> streamDelay {};      // Quantize dos sons longos (-1 = nada pendente)
        // Sons longos: o audio so mistura o som com streamOn ligado. O "parar" do JUCE (stop) fica
        // esperando o audio confirmar e travava a janela por segundos a cada toque do pad; aqui
        // nunca se chama o stop: o som fica "tocando" no JUCE e o CAF-DJ so deixa de misturar.
        std::array<std::atomic<bool>, slots> streamOn {};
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
