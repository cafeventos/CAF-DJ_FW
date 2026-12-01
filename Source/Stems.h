#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <functional>
#include <memory>

namespace cafdj::Stems
{
    /** Stems com IA, etapa 0 (0.74-beta4): o TESTE. Separa a faixa de um deck em voz e instrumental,
        em segundo plano, e mede quanto tempo levou. Serve para decidir, com numeros dos computadores
        do DJ, como a preparacao dos stems vai funcionar (desenho em claude/stems.md). Ainda nao mexe
        no EQ nem em nada do baile.

        A separacao e o Demucs v4 (hybrid transformer, 4 fontes) pelo demucs.cpp (MIT), com o modelo
        htdemucs-4s em float16 (84 MB) na pasta "modelos" ao lado do CAF-DJ.exe. A voz e a fonte
        "vocals"; o instrumental e a soma das outras tres (bateria, baixo e o resto). */

    /** O modelo que vai no zip: modelos\ggml-model-htdemucs-4s-f16.bin, ao lado do programa. */
    juce::File modelFile();

    /** Um arquivo de modelo de verdade tem 84 MB; menos de 50 MB e arquivo quebrado (download pela
        metade) e a separacao sairia como ruido. */
    bool modelLooksReal (const juce::File& model);

    /** O que sobrou de um teste. */
    struct Resultado
    {
        bool ok = false;            // separou e gravou os dois arquivos
        bool parado = false;        // o DJ parou no meio
        juce::String erro;          // o que deu errado (vazio se deu certo ou se foi parado)
        juce::File faixa;
        double segundosMusica = 0.0;
        double segundosLevou = 0.0; // do comeco ao fim, contando ler a faixa e o modelo
        double segundosModelo = 0.0;// so para carregar o modelo
        int processos = 0;          // quantas separacoes rodaram ao mesmo tempo
        juce::File voz, instrumental;
    };

    /** Separa uma faixa de cada vez, numa thread de prioridade baixa (o som e a janela vem antes).
        Divide a faixa em blocos de ~30 s e separa varios blocos ao mesmo tempo, um por nucleo do
        processador; os blocos se cruzam por 2 s, para nao ficar emenda. */
    class Separador : private juce::Thread
    {
    public:
        Separador();
        ~Separador() override;

        /** Comeca a separar. false se ja esta separando outra. processos: quantas separacoes ao
            mesmo tempo (0 = um por nucleo do processador). */
        bool comecar (const juce::File& faixa, const juce::File& pastaSaida, const juce::File& modelo, int processos = 0);

        /** Para no meio. Espera ate esperaMs: o demucs.cpp so olha o pedido entre um pedaco de 7,8 s
            de musica e outro, e num computador lento um pedaco leva dezenas de segundos. */
        void parar (int esperaMs = 30000);

        bool rodando() const                { return isThreadRunning(); }
        float progresso() const             { return progressoTotal.load(); }
        juce::File faixaAtual() const       { return faixa; }

        /** So para os testes automaticos: no lugar da IA, a "voz" sai igual a musica e o instrumental
            mudo. Assim da para conferir a emenda dos blocos (a voz tem que sair identica a faixa). */
        void separacaoFalsaParaTestes (bool sim)    { falsa = sim; }

        /** Em quantos blocos a faixa e dividida (~30 s cada, nunca menos de 1). */
        static int blocosPara (int amostras);

        /** O resultado do ultimo teste (vale quando rodando() ja e false). */
        Resultado ultimo() const            { const juce::ScopedLock l (trava); return ultimoResultado; }

        /** Chamado na thread da janela, ao terminar (deu certo, parou ou deu erro). */
        std::function<void (const Resultado&)> aoTerminar;

        /** Quantos processos ao mesmo tempo, para este computador: um por nucleo, ate 4, e so o que
            couber na memoria (cada um gasta uns 600 MB). */
        static int processosPadrao();
        static int processosPara (int nucleosFisicos, int memoriaMB);

        /** Os nomes dos arquivos gravados: "<faixa> (voz).wav" e "<faixa> (instrumental).wav". */
        static juce::File arquivoVoz (const juce::File& pasta, const juce::File& faixa);
        static juce::File arquivoInstrumental (const juce::File& pasta, const juce::File& faixa);

    private:
        void run() override;
        Resultado separar();

        juce::File faixa, pasta, modelo;
        int processos = 1;
        bool falsa = false;
        std::atomic<float> progressoTotal { 0.0f };
        std::atomic<bool> pararPedido { false };
        juce::CriticalSection trava;
        Resultado ultimoResultado;
        std::shared_ptr<bool> vivo = std::make_shared<bool> (true);    // so lido e mudado na thread da janela
    };

    /** O Config (Avancado) pede o teste por aqui; a janela principal liga isto ao abrir. */
    struct Ligacao
    {
        std::function<void (int deck)> testar;     // comeca (ou para, se ja estiver rodando)
        std::function<bool()> rodando;
    };

    Ligacao& ligacao();
}
