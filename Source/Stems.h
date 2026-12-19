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
        double segundosSoUma = 0.0; // quanto tempo so uma trabalhou porque um deck tocava (0.81-beta3)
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
            mesmo tempo (0 = um por nucleo do processador). Grava WAV em pastaSaida (o teste). */
        bool comecar (const juce::File& faixa, const juce::File& pastaSaida, const juce::File& modelo, int processos = 0);

        /** O mesmo, gravando nos arquivos dados (etapa 1). A extensao escolhe o formato: .flac ou .wav. */
        bool comecarPara (const juce::File& faixa, const juce::File& voz, const juce::File& instrumental,
                          const juce::File& modelo, int processos = 0);

        /** Para no meio. Espera ate esperaMs: o demucs.cpp so olha o pedido entre um pedaco de 7,8 s
            de musica e outro, e num computador lento um pedaco leva dezenas de segundos. */
        void parar (int esperaMs = 30000);

        bool rodando() const                { return isThreadRunning(); }
        /** O aoTerminar chega a janela um instante antes de a thread acabar de sair. */
        void esperaSair()                   { waitForThreadToExit (5000); }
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

        /** 0.81-beta3 (decisao do DJ, 15/12, alternativa A): com algum deck tocando, so 1 separacao
            trabalha e as outras esperam no meio do bloco; com os decks parados, todas voltam. O
            voluntario da Inpulse 500 teve o disco atrasando o som e o sampler demorando ate 0,7 s com
            4 separacoes ao mesmo tempo durante a apresentacao. A janela avisa pelo timer. */
        static void algumDeckTocando (bool tocando);
        static bool soUmaAoVivo();
        static int processosPara (int nucleosFisicos, int memoriaMB);

        /** Os nomes dos arquivos gravados: "<faixa> (voz).wav" e "<faixa> (instrumental).wav". */
        static juce::File arquivoVoz (const juce::File& pasta, const juce::File& faixa);
        static juce::File arquivoInstrumental (const juce::File& pasta, const juce::File& faixa);

    private:
        void run() override;
        Resultado separar();

        juce::File faixa, pasta, modelo, saidaVoz, saidaInstrumental;
        int processos = 1;
        bool falsa = false;
        std::atomic<float> progressoTotal { 0.0f };
        std::atomic<bool> pararPedido { false };
        juce::CriticalSection trava;
        Resultado ultimoResultado;
        std::shared_ptr<bool> vivo = std::make_shared<bool> (true);    // so lido e mudado na thread da janela
    };

    //==============================================================================
    /** Os stems guardados (etapa 1, beta5). Ficam na pasta "CAF-DJ Stems" (Settings::stemsFolder),
        em FLAC: "<nome> (voz).flac" e "<nome> (instrumental).flac" (decisoes do DJ, 02/12: pasta
        propria, os dois arquivos, FLAC). O indice.txt da pasta liga cada faixa aos stems dela:
        caminho completo, nome base e tamanho da faixa (se a faixa mudar de tamanho, os stems nao
        valem mais). Usado so na thread da janela. */
    namespace Guardados
    {
        juce::File pasta();
        /** A faixa tem os dois stems prontos (e nao mudou desde a separacao). */
        bool tem (const juce::File& faixa);
        /** O mesmo, indo ao disco agora (tem guarda a resposta por ate 30 s ou ate o indice mudar). */
        bool temNoDisco (const juce::File& faixa);
        juce::File voz (const juce::File& faixa);
        juce::File instrumental (const juce::File& faixa);
        /** Os nomes que a faixa vai usar ao ser preparada (sem repetir o de outra faixa de mesmo nome). */
        juce::File vozNova (const juce::File& faixa);
        juce::File instrumentalNova (const juce::File& faixa);
        /** Guarda no indice (chamado quando a separacao terminou bem). */
        void registra (const juce::File& faixa, const juce::File& voz);
        /** As faixas com stems prontos, na ordem em que ficaram prontas. Sai na hora, sem ir ao disco (0.81-beta7):
            a conferencia (faixa e stems ainda existem, faixa do mesmo tamanho) roda em segundo plano, e o que
            sumiu sai da lista depois, avisando quem chamou quandoConferir. */
        juce::Array<juce::File> faixas();
        /** Quem avisar quando a conferencia em segundo plano mudar a lista (a Biblioteca). */
        void quandoConferir (std::function<void()> aviso);
        /** Testes: confere agora, na mesma thread, e guarda o resultado. */
        void confereAgora();
        /** O arquivo e um stem (esta na pasta dos stems): nao se oferece separar um stem. */
        bool ehStem (const juce::File&);
        /** Apaga os dois stems da faixa e tira do indice (beta8). false se um arquivo nao saiu. */
        bool apaga (const juce::File& faixa);
        /** A fila guardada ao fechar (beta8, caixa "Continuar a fila ao abrir" da Guia Stems). */
        juce::File arquivoDaFila();
    }

    //==============================================================================
    /** A fila dos stems (etapa 1): uma faixa de cada vez, na ordem pedida, em segundo plano. Os
        pedidos vem do Ctrl+Shift+S (Deck A), Alt+Shift+S (Deck B) e do Ctrl+Shift+S na Biblioteca.
        A fila nao sobrevive a fechar o CAF-DJ. */
    class Fila
    {
    public:
        Fila();
        ~Fila();

        /** Poe a faixa na fila e devolve o que falar ("Stems na fila...", "ja tem stems"...). */
        juce::String pedir (const juce::File& faixa);
        /** Tira a faixa da fila; se ela esta sendo preparada, para a preparacao (beta 0.75).
            false se a faixa nao estava na fila. */
        bool tirar (const juce::File& faixa);
        /** Continua a fila (depois que o teste do Config terminou). */
        void retomar()                          { proxima(); }

        /** "" (nao esta na fila), "na fila" ou "preparando, 40 por cento" (para a lista Meus Stems). */
        juce::String estado (const juce::File& faixa) const;

        /** A que esta sendo preparada (primeiro) e as que esperam. */
        juce::Array<juce::File> esperando() const;

        bool rodando() const                    { return separador.rodando(); }
        float progresso() const                 { return separador.progresso(); }
        juce::File atual() const                { return emPreparo; }

        /** O que falar e anotar quando uma faixa fica pronta ou da erro (a janela liga). */
        std::function<void (const juce::String& fala, const juce::String& evento)> avisar;
        /** O teste do Config esta rodando: a fila espera (dois ao mesmo tempo nao cabem). */
        std::function<bool()> testeRodando;
        /** A fila mudou (a Biblioteca atualiza a lista Meus Stems). */
        std::function<void()> mudou;

        /** O modelo a usar (CAFDJ_STEMS_MODELO nos testes); vazio se nao ha modelo de verdade. */
        static juce::File modeloParaUsar();
        /** So para os testes automaticos: usar este modelo (vazio = o de verdade). */
        static juce::File& modeloDosTestes();

        /** So para os testes: no lugar da IA, a voz sai igual a faixa. */
        void separacaoFalsaParaTestes (bool sim)    { separador.separacaoFalsaParaTestes (sim); }

    private:
        void proxima();
        void terminou (const Resultado&);

        Separador separador;
        juce::Array<juce::File> fila;
        juce::File emPreparo;
        double comecouEm = 0.0;
    };

    /** O Config (Avancado) pede o teste por aqui; a janela principal liga isto ao abrir. */
    struct Ligacao
    {
        std::function<void (int deck)> testar;     // comeca (ou para, se ja estiver rodando)
        std::function<bool()> rodando;
        // Etapa 1: a fila (a Biblioteca usa para a lista Meus Stems e para o Ctrl+Shift+S).
        std::function<juce::String (const juce::File&)> pedir;
        std::function<juce::String (const juce::File&)> estado;
        std::function<juce::Array<juce::File>()> esperando;
        // Beta8: apagar os stems de uma faixa (devolve o que falar) e gravar a fila na hora.
        std::function<juce::String (const juce::File&)> apagar;
        std::function<void()> guardarFila;
        // 0.75: tirar uma faixa da fila (devolve o que falar).
        std::function<juce::String (const juce::File&)> tirarDaFila;
    };

    Ligacao& ligacao();
}
