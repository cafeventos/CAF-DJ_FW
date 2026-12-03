#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>

namespace cafdj::Stems
{
    /** Stems, etapa 2 (0.74-beta6): o deck toca a voz e o instrumental no lugar da musica.

        Decisoes do DJ (28/11 e 02/12): no modo "EQ atua como: Stems", o agudo e a voz e o grave e o
        instrumental; o medio fica sem funcao. Do centro para a direita a parte fica inteira; do
        centro para a esquerda ela vai sumindo ate zerar. Nenhum controle fala nada. Faixa sem stems:
        o EQ continua EQ. Durante a preparacao, os controles da faixa ficam sem efeito.

        Como soa: com os dois knobs no centro, sai a musica ORIGINAL, igualzinha (nada muda ao ligar o
        modo Stems). Mexendo, sai voz x ganho + instrumental x ganho, mais o que a IA nao pos em
        nenhum dos dois (original - voz - instrumental) na medida em que os dois estao ligados.
        O "quanto extrair" (Guia Stems, 0 a 100, como o VirtualDJ) mistura de volta uma parte da
        original: 0 = separacao rigida (o padrao, que o DJ aprovou); 100 = quase nada separado. */

    /** O modo do EQ e o "quanto extrair", lidos pelo audio (a janela atualiza ao abrir e no Config). */
    std::atomic<bool>& modoStems();             // "EQ atua como: Stems"
    std::atomic<float>& extrairTirar();         // 0..1 (de 0 a 100 no Config): vazamento ao tirar a voz
    std::atomic<float>& extrairIsolar();        // 0..1: vazamento ao isolar a voz (tirar o instrumental)
    void lerDoConfig();

    /** O ganho de uma parte para o valor do EQ em dB: 0 dB ou mais = inteira; ate -26 dB vai sumindo;
        o corte (kill) zera. Igual ao caminho do knob: o centro e 0 dB. */
    float ganhoDoEq (float db);

    /** A conta de uma amostra (separada para os testes). o = original, v = voz, i = instrumental. */
    float mistura (float o, float v, float i, float gVoz, float gInstr, float extrTirar, float extrIsolar);

    //==============================================================================
    /** Os stems de uma faixa, carregados na memoria em segundo plano (16 bits, ~42 MB por arquivo
        numa faixa de 4 minutos), para o baile nao depender do disco. Um por faixa carregada no deck;
        some junto com a faixa. */
    class Estado : private juce::Thread
    {
    public:
        /** dbAlto e dbBaixo: o EQ do deck (DeckEffects); eqPlano: o deck liga quando os stems tocam,
            e o EQ de verdade fica plano. */
        Estado (const std::atomic<float>& dbAlto, const std::atomic<float>& dbBaixo, std::atomic<bool>& eqPlano);
        ~Estado() override;

        /** Comeca a carregar os dois arquivos (FLAC). Uma vez so por faixa. */
        void carregar (const juce::File& voz, const juce::File& instrumental);
        bool pronto() const                     { return agora() != nullptr; }
        /** Os stems da faixa foram apagados (beta8): o deck volta a tocar a original na hora. Os dados
            ficam na memoria ate a faixa sair do deck (o audio pode estar lendo). */
        void desligar()                         { desligado.store (true); }
        bool carregando() const                 { return isThreadRunning(); }
        juce::File arquivoVoz() const           { return arqVoz; }

        struct Dados
        {
            static constexpr double taxa = 44100.0;
            std::vector<juce::int16> voz[2], instr[2];
            juce::int64 n = 0;
        };

        const Dados* agora() const              { return desligado.load() ? nullptr : dados.load(); }
        const std::atomic<float>& alto;
        const std::atomic<float>& baixo;
        std::atomic<bool>& plano;

    private:
        void run() override;
        juce::File arqVoz, arqInstr;
        std::unique_ptr<Dados> dono;
        std::atomic<const Dados*> dados { nullptr };
        std::atomic<bool> desligado { false };
    };

    //==============================================================================
    /** Fica entre a leitura adiantada da faixa e o transporte (e no caminho que enche a memoria do
        loop): cada amostra que passa tem a posicao exata na faixa, e os stems da mesma posicao sao
        misturados na hora, com o EQ do momento. Sem stems prontos ou fora do modo Stems, o som passa
        sem mudar nada. */
    class Fonte : public juce::PositionableAudioSource
    {
    public:
        /** taxaDaFonte: a taxa da faixa (a posicao que o leitor informa e nessa taxa).
            principal: so a do deck liga e desliga o EQ plano (a do loop nao).
            saida (beta8, para a memoria do loop): 0 = a mistura com o EQ; 1 = so a voz; 2 = so o
            instrumental (sem EQ; o loop mistura na hora, com o knob do momento). */
        Fonte (juce::PositionableAudioSource& entrada, double taxaDaFonte, std::shared_ptr<Estado> estado, bool principal, int saida = 0);

        void prepareToPlay (int blockSize, double sampleRate) override  { entrada.prepareToPlay (blockSize, sampleRate); }
        void releaseResources() override                                { entrada.releaseResources(); }
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;
        void setNextReadPosition (juce::int64 p) override               { entrada.setNextReadPosition (p); }
        juce::int64 getNextReadPosition() const override                { return entrada.getNextReadPosition(); }
        juce::int64 getTotalLength() const override                     { return entrada.getTotalLength(); }
        bool isLooping() const override                                 { return entrada.isLooping(); }
        void setLooping (bool l) override                               { entrada.setLooping (l); }

    private:
        juce::PositionableAudioSource& entrada;
        const double razao;                 // amostras do stem por amostra da faixa
        std::shared_ptr<Estado> estado;
        const bool principal;
        const int saida;
        float gVozAntes = 1.0f, gInstrAntes = 1.0f;
    };
}
