#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <functional>

namespace cafdj
{
    /** Vigia da janela: uma thread propria que percebe quando a janela parou de responder de vez
        (o caso em que so o Gerenciador de Tarefas fecha o CAF-DJ). O timer da janela avisa que esta
        vivo (beat); se passar do limite sem aviso, o vigia anota no lentidao.txt e, no Windows,
        grava uma "foto" do programa (travou-*.dmp, na pasta CAF-DJ do AppData): mostra em que linha
        do codigo cada parte do CAF-DJ estava parada. Uma foto por travamento, no maximo 3 guardadas. */
    class Watchdog : private juce::Thread
    {
    public:
        /** onHang recebe quantos ms a janela esta parada; vazio = o padrao (lentidao.txt e a foto). */
        explicit Watchdog (int limitMs = 8000, std::function<void (int)> onHang = {}, int shortLimitMs = 0,
                           std::function<void (int)> onShort = {});
        ~Watchdog() override;

        /** Chamado pelo timer da janela: estou vivo. */
        void beat()     { lastBeat.store (now()); noteWindowThread(); }

        /** Relogio em ms que nao anda com o computador suspenso ou hibernado (no Windows). */
        static juce::uint32 now();

        /** O vigia do programa (criado no Main, depois da janela); nos testes nao existe. */
        static void beatIfRunning()     { if (auto* w = running.load()) w->beat(); }
        static std::atomic<Watchdog*> running;

        int hangsSeen() const     { return hangs.load(); }

        /** Grava a foto do programa (Windows). Devolve o arquivo, ou nada se nao deu. Guarda so as 3
            mais novas de cada prefixo. */
        static juce::File writeDump (const juce::String& prefix = "travou");

        /** Tela parada curta (alpha4): as de 1,5 a 2 s nunca chegavam aos 8 s do vigia e ficavam sem
            explicacao. Com shortLimitMs > 0, quando a janela fica calada por esse tempo o vigia olha
            onde ela esta parada (uma amostra da pilha, ver sampleWindowStack) e anota no lentidao.txt.
            Uma por parada. onShort substitui a anotacao (testes). */
        int shortSamples() const     { return shorts.load(); }

        /** Onde a thread da janela esta agora: o modulo da instrucao atual e os enderecos da pilha
            que caem dentro de modulos (CAF-DJ.exe+0x1234, ntdll.dll+0x...). Com o CAF-DJ.pdb da mesma
            versao, os do CAF-DJ.exe viram nomes de funcao. Pausa a janela por alguns microssegundos
            (nao o som, ao contrario do .dmp, que pausa todas as threads). Vazio fora do Windows. */
        static juce::String sampleWindowStack();

        /** A amostra da pilha mostra a janela presa dentro da placa de video (Direct2D, Direct3D ou o
            driver da Intel, NVIDIA ou AMD)? (beta3) */
        static bool presaNaPlacaDeVideo (const juce::String& amostra);

        /** Quantas telas paradas, desde que o programa abriu, foram dentro da placa de video. A janela
            olha isto e, a partir de 2, passa a desenhar pelo processador (o "plano B" de 01/12: a
            beta2 travou ate 20 s seguidos dentro do driver da Intel no computador do DJ). */
        static std::atomic<int> paradasNaPlaca;

        /** Enquanto uma caixa do proprio Windows estiver aberta (escolher arquivo, escolher pasta),
            o timer da janela nao roda: quem esta rodando e o laco da caixa, dentro do Windows. Para
            o DJ nao e travamento nenhum - a caixa responde normalmente -, mas o vigia via a janela
            calada e anotava "janela travada", enchendo o lentidao.txt de alarme falso.

            Use a Pausa em volta da caixa. Se por algum motivo a caixa nunca se fechar, a pausa
            acaba sozinha depois de dez minutos, para o vigia nao ficar desligado para sempre. */
        struct Pausa
        {
            Pausa();
            ~Pausa();
        };

        static bool pausado();

    private:
        void run() override;
        static void noteWindowThread();
        static std::atomic<unsigned long> windowThreadId;

        const int limit;
        const int shortLimit;
        std::function<void (int)> onHang, onShort;
        std::atomic<int> shorts { 0 };
        std::atomic<juce::uint32> lastBeat { 0 };
        std::atomic<int> hangs { 0 };

        static std::atomic<int> pausas;
        static std::atomic<juce::uint32> pausaDesde;
    };
}
