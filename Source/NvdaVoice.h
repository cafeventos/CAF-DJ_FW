#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>

namespace cafdj
{
    /** Voz do NVDA no fone da controladora.
        O complemento do NVDA "CAF-DJ: voz no fone" entrega ao CAF-DJ o som que o NVDA ia tocar
        (pelo canal \\.\pipe\CAF-DJ-voz) e toca silencio no computador. O CAF-DJ mistura esse som so
        nos canais do fone (3 e 4 da FLX4, da DDJ-400 e da Numark): o publico nao ouve.
        Seguranca: o canal so fica aberto enquanto o CAF-DJ esta aberto e ha saida de fone. Se o
        CAF-DJ fechar ou travar, o complemento percebe e o NVDA volta a falar no computador na hora.

        Mensagens (todas com 20 bytes de cabecalho, em little endian):
          "CDJA" + id do tocador (uint32) + taxa (uint32) + canais (uint16) + bits (uint16) + bytes (uint32) + PCM
          "CDJS" + id do tocador + zeros: o NVDA parou de falar (cala o que ainda estava para tocar).
          "CDJI" + id do tocador + zeros: fim da fala (o silencio do comeco da proxima e cortado). */
    class NvdaVoice : private juce::Thread
    {
    public:
        NvdaVoice();
        ~NvdaVoice() override;

        /** Liga (abre o canal para o complemento) ou desliga (o NVDA volta a falar no computador). */
        void setEnabled (bool on);
        bool isEnabled() const          { return enabled.load(); }

        /** O complemento esta ligado agora (recebeu som ha pouco ou esta conectado). */
        bool isConnected() const        { return connected.load(); }

        /** Na preparacao do audio: a taxa da placa. */
        void prepare (double deviceRate);

        /** No audio: soma a voz nos dois canais dados (o fone). */
        void mixInto (juce::AudioBuffer<float>& out, int left, int right, int start, int n, float gain);

        /** O volume da voz com o knob de fone das mesas MIDI (Numark, Hercules). 0.75-beta4 (opcao "b" do DJ):
            a voz segue o knob e nunca some. 0.75-beta5 (pedido do DJ, 06/12): o quanto ela abaixa e escolhido
            na guia NVDA (0% a 95%, comeca em 80%, o minimo de 20% da beta4).
            phonesGain = o ganho do fone (knob ao quadrado). drop = 0..0.95. A voz acompanha o knob por todo o
            curso: knob no maximo = voz inteira; knob no zero = 1 - drop. Na FLX4 o knob e da placa e o ganho
            fica em 1, entao nada muda. */
        static float gainForPhones (float phonesGain, float drop)
        {
            const float d = juce::jlimit (0.0f, 0.95f, drop);
            return 1.0f - d * (1.0f - juce::jlimit (0.0f, 1.0f, phonesGain));
        }
        static float gainForPhones (float phonesGain)     { return gainForPhones (phonesGain, knobDrop().load()); }
        /** O valor da guia NVDA (lido na thread do som). */
        static std::atomic<float>& knobDrop()             { static std::atomic<float> d { 0.8f }; return d; }
        static void setKnobDropPercent (int p)            { knobDrop().store (juce::jlimit (0, 95, p) / 100.0f); }

        // Usado pela leitura do canal (e pelos testes).
        void receive (juce::uint32 player, const void* pcm, int bytes, int rate, int channels, int bits);
        void stopPlayer (juce::uint32 player);
        void endOfSpeech (juce::uint32 player);
        /** Le as mensagens completas do comeco de data (e as tira de la); o resto espera mais bytes. */
        void consume (std::vector<juce::uint8>& data);

        /** O complemento, ao lado do CAF-DJ.exe (abrir o arquivo faz o NVDA perguntar se instala). */
        static juce::File addonFile();
        /** O complemento esta no NVDA (instalado, ou esperando o NVDA reiniciar). */
        static bool addonInstalled();

        /** O nome do canal (para o complemento). */
        static constexpr const char* pipeName = "\\\\.\\pipe\\CAF-DJ-voz";

    private:
        void run() override;
        bool audioRunning() const;

        struct Stream
        {
            juce::uint32 player = 0;            // 0 = livre
            juce::uint32 lastUsedMs = 0;
            int rate = 0;
            bool trimming = true;
            std::vector<float> pendingL, pendingR;
            juce::LagrangeInterpolator interpL, interpR;
            juce::AbstractFifo fifo { 1 << 17 };
            std::vector<float> bufL, bufR;
            juce::int64 written = 0;                // quadros postos na fila (so a leitura do canal)
            juce::int64 readCount = 0;              // quadros tirados da fila (so o audio)
            std::atomic<juce::int64> flushTo { 0 }; // o audio descarta ate este quadro
            Stream() : bufL ((size_t) (1 << 17)), bufR ((size_t) (1 << 17)) {}
        };

        Stream& streamFor (juce::uint32 player);

        static constexpr int maxStreams = 4;
        std::array<Stream, maxStreams> streams;
        std::atomic<double> deviceRate { 44100.0 };
        std::atomic<bool> enabled { false }, connected { false };
        std::atomic<juce::uint32> lastMixMs { 0 };     // o ultimo bloco de audio (0 = ainda nenhum)
        std::vector<float> tmpL, tmpR;
       #if JUCE_WINDOWS
        void* stopEvent = nullptr;
       #endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NvdaVoice)
    };
}
