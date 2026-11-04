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
        explicit Watchdog (int limitMs = 8000, std::function<void (int)> onHang = {});
        ~Watchdog() override;

        /** Chamado pelo timer da janela: estou vivo. */
        void beat()     { lastBeat.store (now()); }

        /** Relogio em ms que nao anda com o computador suspenso ou hibernado (no Windows). */
        static juce::uint32 now();

        /** O vigia do programa (criado no Main, depois da janela); nos testes nao existe. */
        static void beatIfRunning()     { if (auto* w = running.load()) w->beat(); }
        static std::atomic<Watchdog*> running;

        int hangsSeen() const     { return hangs.load(); }

        /** Grava a foto do programa (Windows). Devolve o arquivo, ou nada se nao deu. */
        static juce::File writeDump();

    private:
        void run() override;

        const int limit;
        std::function<void (int)> onHang;
        std::atomic<juce::uint32> lastBeat { 0 };
        std::atomic<int> hangs { 0 };
    };
}
