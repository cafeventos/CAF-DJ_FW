#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** A caixa do Windows de escolher arquivo ou pasta (0.82-beta4, DJ em 23/12).

        O JUCE abre essa caixa numa outra thread e sem dizer ao Windows que ela pertence a janela do
        CAF-DJ. As vezes ela nascia atras do CAF-DJ: a tela principal ficava bloqueada esperando a escolha,
        o NVDA nao achava a caixa, e para o DJ "a janela travou" (o vigia fica em pausa nessa hora, entao o
        log nao mostrava nada; 23/12 21:50, quase 10 minutos).

        vigiar(), logo depois do launchAsync: enquanto a caixa estiver aberta, se o CAF-DJ estiver na frente
        no lugar dela, ela volta para a frente. Quando ela fecha, uma linha no eventos.txt: quanto demorou
        para abrir, quanto tempo ficou aberta e quantas vezes precisou ser trazida. Fora do Windows nao faz
        nada. */
    namespace CaixaArquivo
    {
        /** onde: para o registro ("Carregar faixa", "Gerar Logs"...). Texto fixo. */
        void vigiar (const char* onde);

        /** As linhas do eventos.txt (separadas para os testes). */
        juce::String textoFechou (const char* onde, int msParaAbrir, double segundosAberta, int trazidas);
        juce::String textoNaoApareceu (const char* onde, int segundos);
    }
}
