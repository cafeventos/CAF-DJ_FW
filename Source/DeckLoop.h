#pragma once

#include <JuceHeader.h>
#include "StemsDeck.h"

namespace cafdj
{
    /** Loops sem emenda.
        Fica entre o leitor da faixa (AudioTransportSource) e o controle de tempo.
        O trecho do loop e lido do arquivo para a memoria; quando a faixa chega no fim do loop,
        o som passa a sair da memoria, voltando ao inicio sem buraco. Ao sair do loop, o som
        segue da memoria ate o fim do trecho e so entao volta para o leitor, que ficou
        esperando exatamente ali: a musica continua sem emenda.
        Tamanho maximo: 32 segundos. */
    class DeckLoop : public juce::AudioSource
    {
    public:
        static constexpr double maxSeconds = 32.0;
        static constexpr double minSeconds = 0.03;

        DeckLoop (juce::AudioTransportSource& transport, juce::AudioFormatManager& formats);
        ~DeckLoop() override;

        void prepareToPlay (int blockSize, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

        // --- Comandos (thread da interface) ---
        /** Faixa nova (ou vazia): esquece o loop guardado. */
        void setFile (const juce::File&);
        /** Stems: o loop guarda a original, so a voz (saida 1) e so o instrumental (saida 2), e mistura
            na hora com o knob do momento (beta8; na beta6 guardava a mistura e o knob so valia no fim
            do loop). */
        using Envolver = std::function<std::unique_ptr<juce::PositionableAudioSource> (juce::PositionableAudioSource&, int saida)>;
        /** Chave propria, separada do readerLock (0.78-beta2): o ajudante que prepara o loop segura o
            readerLock enquanto percorre o MP3 inteiro, e num HD isso passa de 1 segundo. Com a mesma
            chave, a janela esperava por ele ao carregar a faixa (Mixtrack Pro FX, 09/12: 1,4 s). */
        void setEnvolver (Envolver e)           { const juce::SpinLock::ScopedLockType el (envolverLock); envolver = std::move (e); }
        void setStems (std::shared_ptr<Stems::Estado> e)     { std::atomic_store (&estadoStems, std::move (e)); }

        /** Loop de start a end. Devolve false se nao conseguir ler o trecho.
            closeAtCurrentPosition = true (LOOP OUT): o fim e a posicao atual da faixa, e ja volta para o inicio.
            jumpNow = true (RELOOP): volta para o inicio na hora.
            Os dois false (pads de loop): toca ate o fim e ai comeca a repetir. */
        bool activate (double start, double end, bool closeAtCurrentPosition, bool jumpNow, double minimo = minSeconds);
        /** Loop Roll: 1/32 de batida a 140 BPM tem 13 ms. */
        static constexpr double minRollSeconds = 0.008;

        /** RELOOP com o loop guardado. */
        bool reloop();
        /** Sai do loop: a musica segue em frente, sem emenda. */
        void exit();
        /** Cancela na hora (quando o DJ muda a posicao da faixa). O loop fica guardado para o RELOOP. */
        void cancel();

        /** Para os testes: o leitor do loop ja foi entregue pelo Warmer. */
        bool leitorPronto() const               { const juce::ScopedLock rl (readerLock); return loopReader != nullptr; }
        /** Metade ou dobro do tamanho do loop (CUE/LOOP CALL). */
        bool resize (double factor);
        /** Move o loop inteiro (mesmo tamanho) seconds para a frente (+) ou para tras (-), como o "loop shift"
            do rekordbox: o som continua no mesmo ponto dentro do loop, entao nao sai do tempo. So com o loop
            ligado. Devolve false se o trecho novo passar do comeco ou do fim da faixa. */
        bool shift (double seconds);
        /** Ajuste do inicio ou do fim pelo jog (0.81-beta5, manual da FLX4): o loop passa a ser de newStart a
            newEnd sem parar o som; repetindo, o ponto ouvido continua o mesmo (ou volta para dentro do loop
            novo). So com o loop ligado. */
        bool ajusta (double newStart, double newEnd);

        bool isActive() const;              // repetindo, ou esperando chegar no fim para repetir
        bool isRepeating() const;           // o som esta saindo da memoria
        bool hasLoop() const;               // ha um loop guardado (para o RELOOP)
        double loopStart() const;
        double loopEnd() const;
        double length() const               { return loopEnd() - loopStart(); }

        /** Posicao que o DJ ouve (dentro do loop, quando esta repetindo). */
        double currentPosition (double transportSeconds) const;

    private:
        /** destVoz/destInstr (stems): preenchidos so se os stems da faixa ja estao na memoria. */
        bool fillMemory (double start, double end, juce::AudioBuffer<float>& dest,
                         juce::AudioBuffer<float>* destVoz = nullptr, juce::AudioBuffer<float>* destInstr = nullptr);
        void readMemory (juce::AudioBuffer<float>& out, int offset, int count);
        /** Copia count amostras da memoria (a partir de pos): a original, ou a mistura dos stems. */
        void copiaDaMemoria (juce::AudioBuffer<float>& out, int offset, int pos, int count);

        juce::AudioTransportSource& transport;
        juce::AudioFormatManager& formats;
        juce::File file;

        // Leitor do arquivo guardado entre um loop e outro: abrir de novo a cada loop (e, no MP3,
        // percorrer o arquivo ate o ponto) demorava ate 2 segundos.
        std::unique_ptr<juce::AudioFormatReader> loopReader;
        juce::CriticalSection readerLock;
        Envolver envolver;      // Stems (beta6), trocado e copiado so com o envolverLock
        juce::SpinLock envolverLock;
        std::shared_ptr<Stems::Estado> estadoStems;     // lido pelo audio com std::atomic_load
        juce::AudioBuffer<float> memVoz, memInstr;      // stems do trecho (beta8); trocados com a memoria
        bool memStems = false;
        float gVozAntes = 1.0f, gInstrAntes = 1.0f;

        // Abre o leitor do loop logo que a faixa carrega, em segundo plano, e percorre o arquivo ate
        // o fim (no MP3, isso monta o mapa dos quadros). Sem isso, o primeiro Loop Out ou loop da
        // faixa abria o arquivo na hora e a tela parava 1,5 a 2 segundos.
        //
        // 0.82-beta5 (log do voluntario da RMX 2, 23/12): antes o setFile parava esta thread a cada LOAD e
        // esperava ate 4 s (DeckLoop::setFile -> stopThread); no notebook de 2 nucleos o LOAD seguido travou
        // a janela de 1 a 9,8 s. E, passados os 4 s, o JUCE MATA a thread no meio da leitura do MP3, com a
        // trava do leitor presa e talvez no meio da memoria do programa (suspeita das quedas). Agora a thread
        // fica viva o tempo todo, le num leitor so dela, sem trava nenhuma, e so entrega o leitor se a faixa
        // ainda for a mesma. O LOAD nao espera nada.
        struct Warmer : juce::Thread
        {
            explicit Warmer (DeckLoop& l) : juce::Thread ("CAF-DJ loop"), owner (l) {}
            void run() override;
            DeckLoop& owner;
        };
        Warmer warmer { *this };
        juce::CriticalSection pedidoLock;       // so para trocar o pedido abaixo (instantaneo)
        juce::File pedido;                      // a faixa que o Warmer deve abrir
        int pedidoGeracao = 0;                  // muda a cada setFile: o Warmer descarta leitura velha
        double rate = 44100.0;

        mutable juce::SpinLock lock;

        // Estado usado pelo audio (protegido pela trava).
        juce::AudioBuffer<float> memory, spare;
        int memLength = 0, memPos = 0;
        juce::int64 startSample = 0, endSample = 0;
        bool armed = false;         // loop ligado
        bool wrapping = false;      // som saindo da memoria
        bool exiting = false;       // saindo: segue ate o fim do trecho e volta para a faixa
        bool closePending = false;  // LOOP OUT: o fim e onde a faixa estiver no proximo bloco
        bool wasPlaying = false;

        juce::AudioBuffer<float> pending;   // o pedacinho da faixa que passou do fim do loop
        int pendingLength = 0, pendingPos = 0;

        // Depois de reposicionar o leitor da faixa, ele corre em silencio ate o fim do loop,
        // para estar "aquecido" e sem estalo na hora de sair.
        juce::AudioBuffer<float> scratch;
        bool catchUp = false;
        void seekTransportTo (double endSeconds);
        void runCatchUp();

        void processBlock (const juce::AudioSourceChannelInfo&);
        void publish();

        // Copia do estado para a tela, atualizada pelo audio a cada bloco.
        std::atomic<bool> pubActive { false }, pubRepeating { false }, pubHasLoop { false };
        std::atomic<double> pubStart { 0.0 }, pubEnd { 0.0 }, pubPosition { 0.0 }, pubPendingSeconds { 0.0 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckLoop)
    };
}
