#pragma once

#include <JuceHeader.h>
#include <functional>
#include <vector>

namespace cafdj::Traducoes
{
    /** "Procurar traduções atualizadas" (Config, Idiomas; 0.75-beta4). O CAF-DJ so fala com a internet
        quando o DJ aperta o botao: baixa a lista do site e os arquivos de idioma que mudaram, para a pasta
        lang do usuario (que vale mais que a do programa). Nada e enviado alem do pedido dos arquivos.

        No site (www.cafeventos.com.br/cafdjfw/lang/) ficam os .txt e a lista.txt, uma linha por idioma:
            codigo|nome|impressao do arquivo (FNV-1a 64 bits do UTF-8, sem a marca do UTF-8, quebras \n)
        Um arquivo que o tradutor mudou no editor (diferente do original do programa e do ultimo baixado)
        nao e substituido: o trabalho dele nao se perde. */
    constexpr const char* endereco = "https://www.cafeventos.com.br/cafdjfw/lang/";

    struct Publicada { juce::String codigo, nome, md5; };

    /** As linhas da lista.txt (as que comecam com ; ou estao vazias ficam de fora). */
    std::vector<Publicada> leLista (const juce::String& texto);

    /** A impressao do conteudo, do jeito da lista (FNV-1a 64 bits; sem a marca do UTF-8, quebras \n). */
    juce::String md5 (const juce::String& conteudo);

    struct Resultado
    {
        bool semSite = false;                   // nao conseguiu baixar a lista
        juce::StringArray baixados;             // nomes dos idiomas atualizados
        juce::StringArray comEdicoes;           // nomes dos que tem alteracoes do tradutor
        juce::StringArray falharam;             // nomes dos que nao vieram certos
    };

    /** O trabalho todo, com o "baixar" de fora (o programa usa a internet; os testes, um mapa). */
    Resultado atualiza (const std::function<juce::String (const juce::String& arquivo)>& baixa,
                        const juce::File& pastaDoPrograma, const juce::File& pastaDoUsuario);

    /** Faz tudo em segundo plano e chama 'pronto' na janela. */
    void procura (std::function<void (const Resultado&)> pronto);

    /** A frase que o NVDA fala no fim. */
    juce::String fala (const Resultado&);
}
