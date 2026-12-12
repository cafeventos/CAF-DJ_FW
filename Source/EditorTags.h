#pragma once

#include <JuceHeader.h>
#include <array>
#include "TagsArquivo.h"
#include "Beats.h"
#include "Widgets.h"

namespace cafdj
{
    /** Editor de tags (0.80, decisoes do DJ de 10/12 e 11/12).
        - Abre so pelo menu de contexto da faixa na Biblioteca ("Editar tags").
        - Oito campos: Titulo, Artista, Album, Genero, Ano, BPM, Tom e Comentario.
        - Enter em qualquer campo salva; Esc cancela. Botoes Salvar e Cancelar no fim, com o Tab.
        - Grava no proprio arquivo (TagsArquivo, TagLib), sem copia.
        - Faixa tocando num deck: avisa e nao grava. Faixa num deck parado: grava e o deck recarrega a faixa
          (mesma posicao e mesmo ponto de cue), para nao continuar lendo o arquivo antigo.
        - Faixa na fila dos stems ou sendo analisada: avisa e nao grava.
        - BPM digitado vale como "ajustado por voce" (tap): nenhuma analise troca depois. */
    namespace EditorTags
    {
        /** Ligacao com o resto do programa (MainComponent), como AnaliseLigacao. */
        struct Ligacao
        {
            /** Por que a faixa nao pode ser editada agora (o que falar), ou vazio. */
            std::function<juce::String (const juce::File&)> ocupada;
            /** Depois de gravar: recarrega os decks parados com a faixa. Devolve o que falar a mais
                (", deck A atualizado"), ou vazio. */
            std::function<juce::String (const juce::File&)> gravou;
            /** Antes de gravar: os decks parados com a faixa soltam o arquivo (0.80-beta3: o leitor do Windows
                para M4A segura o arquivo e a TagLib nao conseguia gravar). Depois, gravando ou nao, o gravou
                (ou o recarregar, na falha) carrega de novo. */
            std::function<void (const juce::File&)> soltar, recarregar;
            /** O grid ficou pronto (analise so da fase, com o BPM digitado): os decks com a faixa e com o
                grid provisorio (ancora 0) recebem o novo. */
            std::function<void (const juce::File&, const TrackBeats&)> gridPronto;
        };
        Ligacao& ligacao();

        /** Abre a janela. aoFechar: chamado quando ela fecha (ou quando nem abre), com o que falar depois de
            devolver o foco para a Biblioteca ("Tags salvas", o motivo de nao abrir; vazio no Esc/Cancelar). */
        void abrir (const juce::File& faixa, juce::Component* perto, std::function<void (const juce::String&)> aoFechar);

        //==============================================================================
        // Separado para os testes.
        /** "128", "123,5", "123.35"; vazio = 0. false = nao e numero ou fora de 40 a 300. */
        bool lerBpm (const juce::String& texto, double& bpm);
        /** O BPM que o campo mostra: o exato guardado pelo CAF-DJ (ajustado pelo DJ) quando o arquivo so tem
            o inteiro dele (M4A: 73 no arquivo, 73,3 guardado); senao, o do arquivo. */
        double bpmParaMostrar (const juce::File& faixa, double bpmDoArquivo);
        /** O BPM no campo: "128", "124,5" (em ingles com ponto); 0 = vazio. */
        juce::String textoDoBpm (double bpm);
        /** "1998"; vazio = 0. false = nao sao 4 algarismos entre 1900 e 2100. */
        bool lerAno (const juce::String& texto, int& ano);

        /** Depois de gravar um BPM novo (> 0): guarda como ajustado pelo DJ. Com grid guardado, mantem a
            ancora; sem grid, guarda com ancora 0 e procura a fase em segundo plano (analise com o BPM fixo),
            chamando gridPronto ao terminar. */
        void guardarBpm (const juce::File& faixa, double bpm);

        //==============================================================================
        class Janela : public juce::Component
        {
        public:
            Janela (const juce::File& faixa, const TagsArquivo::Campos& lidos);
            ~Janela() override;

            void resized() override;
            void paint (juce::Graphics&) override;
            void focusFirst();

            /** Salva (Enter ou botao Salvar). Devolve o que foi falado; true em fechar quando deu certo
                ou nada mudou. */
            juce::String salvar (bool& fechar);

            enum Campo { titulo, artista, album, genero, ano, bpm, tom, comentario, numCampos };
            juce::TextEditor& campo (Campo c)       { return *campos[(size_t) c]; }

            std::function<void (const juce::String&)> aoFechar;

        private:
            class Caixa : public juce::TextEditor
            {
            public:
                explicit Caixa (Janela& j) : dono (j) {}
                bool keyPressed (const juce::KeyPress&) override;
            private:
                Janela& dono;
            };

            void fecha();

            juce::File faixa;
            TagsArquivo::Campos antes;
            juce::String falaAoFechar;
            std::array<std::unique_ptr<Caixa>, numCampos> campos;
            std::array<juce::Label, numCampos> rotulos;
            CafButton salvarBotao, cancelarBotao;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Janela)
        };
    }
}
