#pragma once

#include <JuceHeader.h>
#include <deque>
#include <functional>

namespace cafdj
{
    /** "Analisar faixa" e "Analisar pasta" no menu de contexto da Biblioteca (0.77, decisao do DJ em 09/12).
        Faz as mesmas analises de quando a faixa e carregada no deck (BPM e grid, tom, volume para o ganho
        automatico), antes de carregar, e guarda tudo: ao carregar, o deck ja encontra pronto, e as setas
        da Biblioteca ja falam o BPM.
        - Uma faixa de cada vez, numa thread de prioridade baixa.
        - Nao analisa enquanto algum deck toca (decisao do DJ): espera a musica parar.
        - Faixa ja analisada (BPM e volume guardados) fica de fora; o BPM ajustado pelo DJ nunca e trocado.
        - "Analisar pasta": so as faixas soltas da pasta, sem as subpastas.
        - Fala so no comeco e no fim; "Analisar pasta" de novo, no meio, fala o andamento. */
    class AnaliseBiblioteca : private juce::Timer
    {
    public:
        AnaliseBiblioteca();
        ~AnaliseBiblioteca() override;

        /** Algum deck tocando (a analise espera). */
        std::function<bool()> algumDeckTocando;

        /** Devolvem o que falar. */
        juce::String analisarFaixa (const juce::File&);
        juce::String analisarPasta (const juce::File& pasta);

        /** A faixa ja tem BPM e volume guardados. */
        static bool jaAnalisada (const juce::File&);

        // Para os testes.
        int naFila() const                  { return (int) fila.size() + (trabalhando ? 1 : 0); }
        bool ocupada() const                { return trabalhando; }
        /** A faixa esta na fila ou sendo analisada agora (o editor de tags espera). */
        bool usa (const juce::File& f) const
        {
            return (trabalhando && f == atual) || std::find (fila.begin(), fila.end(), f) != fila.end();
        }
        void rodarAgora()                   { timerCallback(); }

        /** O resultado de uma faixa, calculado fora da thread da interface. */
        struct Resultado
        {
            juce::File faixa;
            double bpm = 0.0, ancora = 0.0;
            juce::String tom;
            double lufs = -100.0, pico = 0.0;
        };
        static Resultado analisarAgora (const juce::File&);
        static void guardar (const Resultado&);

    private:
        void timerCallback() override;
        void terminou (const Resultado&);

        std::deque<juce::File> fila;
        bool trabalhando = false;
        juce::File atual;                   // a faixa sendo analisada agora
        bool lotePasta = false;             // o lote de agora veio de "Analisar pasta" (fala no fim)
        int totalLote = 0, feitasLote = 0;
        juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ analise")
                                                          .withNumberOfThreads (1)
                                                          .withDesiredThreadPriority (juce::Thread::Priority::low) };
        std::shared_ptr<bool> vivo = std::make_shared<bool> (true);
    };

    /** Ligacao com a Biblioteca (o menu de contexto), como Stems::ligacao(). */
    namespace AnaliseLigacao
    {
        struct Ligacao
        {
            std::function<juce::String (const juce::File&)> faixa;
            std::function<juce::String (const juce::File&)> pasta;
        };
        Ligacao& ligacao();
    }
}
