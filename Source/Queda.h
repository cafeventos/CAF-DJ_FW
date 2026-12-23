#pragma once

#include <JuceHeader.h>
#include <functional>

namespace cafdj
{
    /** Queda do programa (0.82-beta3, pedido do DJ em 23/12).

        Em 23/12 o CAF-DJ caiu no notebook do DJ (acesso invalido, c0000005) sem deixar nada: o vigia so
        grava a foto (travou-*.dmp) quando a janela para 8 s, e uma queda e instantanea. O Windows anotou
        so o endereco: o fim de um Timer::callAfterDelay, com a memoria do lembrete ja estragada.

        A) instalar(): quando o programa cair, grava caiu-*.dmp na pasta do CAF-DJ (pilha de todas as
           partes do programa naquele instante; o Gerar Logs leva todo *.dmp) e uma linha no eventos.txt
           com o erro, o endereco e as ultimas acoes adiadas. Depois deixa o Windows seguir como antes.
        B) depois(): no lugar do juce::Timer::callAfterDelay, com um nome. As ultimas acoes adiadas que
           rodaram ficam anotadas (sem memoria nova: so o nome, um texto fixo) e saem na linha da queda. */
    namespace Queda
    {
        /** Uma vez, no comeco do programa (depois de saber a pasta do CAF-DJ). Fora do Windows nao faz nada. */
        void instalar();

        /** Algum driver ou DLL pode trocar o guarda do Windows: o vigia chama isto de vez em quando. */
        void reforcar();

        /** Igual ao juce::Timer::callAfterDelay, anotando o nome quando roda. nome: texto fixo ("..."). */
        void depois (int milissegundos, const char* nome, std::function<void()> acao);

        /** As ultimas acoes adiadas, da mais nova para a mais antiga, com a hora e se terminaram. */
        juce::String ultimasAdiadas();

        /** A linha que vai para o eventos.txt quando o programa cai (sem a hora). Separada para os testes. */
        juce::String textoDaQueda (unsigned int codigo, const juce::String& onde, const juce::String& foto);

        /** O que o codigo de erro do Windows quer dizer, em palavras. */
        juce::String nomeDoErro (unsigned int codigo);
    }
}
