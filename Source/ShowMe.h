#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Show Me: as fotos da festa no telao, no ritmo que o DJ escolher, enquanto ele mixa.
        Este arquivo e so a lista das fotos e o projeto salvo (nada de tela nem de audio aqui):
        ler a pasta, por em ordem, medir cada foto sem abrir ela inteira, achar o que pode dar
        problema no telao e dizer tudo isso em palavras, que e como o DJ cego confere a sequencia. */
    struct Photo
    {
        juce::File file;
        int number = -1;            // o numero no nome do arquivo (-1 = sem numero)
        int width = 0, height = 0;  // 0 = nao deu para medir
        int orientation = 1;        // EXIF: 1 = em pe; 3, 6 e 8 = girada; 2, 4, 5 e 7 = espelhada
        int extraQuarters = 0;      // giros de 90 graus para a direita que o DJ pediu (0 a 3)
        bool isImage = false;       // o arquivo e mesmo uma imagem (jpeg, png ou gif)
        bool repeatedNumber = false;

        /** Quantos quartos de volta para a direita a foto leva no telao, somando o que o EXIF manda
            e o que o DJ pediu. A etiqueta EXIF pode estar errada - duas fotos do DJ diziam "em pe"
            com os pixels deitados -, e ele nao tem como ver isso: dai o giro na mao. */
        int quarters() const
        {
            const int doExif = orientation == 3 || orientation == 4 ? 2
                             : orientation == 6 || orientation == 5 ? 1
                             : orientation == 8 || orientation == 7 ? 3 : 0;
            return (doExif + extraQuarters) & 3;
        }

        /** Virada de lado: no telao, largura e altura trocam. */
        bool turned() const         { return (quarters() & 1) != 0; }
        int shownWidth() const      { return turned() ? height : width; }
        int shownHeight() const     { return turned() ? width : height; }
    };

    namespace ShowMe
    {
        /** Quantos pixels de largura uma foto precisa ter para nao sair borrada numa TV Full HD. */
        constexpr int smallWidth = 1280;

        /** As fotos da pasta, na ordem da familia: pelo nome, com ordem numerica (foto2 antes de
            foto10). Arquivos que nao sao imagem entram no fim, marcados, para o DJ saber que estao la. */
        juce::Array<Photo> scan (const juce::File& folder);

        /** O numero no nome ("foto12.jpg" = 12; "IMG_0345" = 345); -1 se nao tem numero. */
        int numberIn (const juce::String& fileName);

        /** Mede a foto sem abrir ela inteira (le o cabecalho do arquivo) e pega a orientacao EXIF.
            Devolve falso se o arquivo nao e uma imagem que o CAF-DJ saiba mostrar. */
        bool measure (const juce::File& file, int& width, int& height, int& orientation);

        /** A linha falada de uma foto: "Foto 12 de 80, foto12, retrato, pequena (pode sair borrada
            no telao)". index comeca em 0. */
        juce::String rowText (const juce::Array<Photo>& photos, int index);

        /** Aviso sobre a sequencia ("Faltam os numeros 13 e 14") ou vazio se esta inteira. */
        juce::String sequenceWarning (const juce::Array<Photo>& photos);

        /** O projeto: a pasta, as fotos tiradas da lista, o tempo por foto e as musicas.
            Monta em casa, na festa so abre e toca. */
        /** Estilo da mensagem final (0.74-beta1): a cor da faixa e os enfeites dos dois lados do texto. */
    enum class CardStyle { simples = 0, coracoes, estrelas, baloes, formatura, bodas, count };

    struct Project
        {
            juce::File folder;
            juce::StringArray removed;          // nomes de arquivos que o DJ tirou da lista
            juce::StringPairArray turns;        // nome do arquivo -> quantos giros de 90 graus o DJ pediu
            juce::Array<juce::File> music;      // as musicas, na ordem em que vao para o deck
            double secondsPerPhoto = 6.0;       // 2 a 15
            double transitionSeconds = 1.0;     // 0,5 a 3
            int deck = 0;                       // 0 = Deck A, 1 = Deck B
            bool speakNames = false;            // falar o nome de cada foto durante a exibicao
            int atEnd = 0;                      // 0 = parar na ultima foto, 1 = repetir, 2 = tela preta
            double fadeOutSeconds = 0.0;        // baixar a musica para acabar junto com a ultima foto (0 = nao)
            juce::String screenName;            // tela de saida (vazio = a segunda tela, qualquer uma)
            bool slowZoom = true;               // zoom lento em cada foto (0.74-beta1)
            juce::String endMessage;            // texto por cima da ultima foto ("Feliz 15 anos, Maria!")
            int cardStyle = 0;                  // estilo da mensagem: ver ShowMe::CardStyle

            bool save (const juce::File& toFile) const;
            static Project load (const juce::File& fromFile);
            /** As fotos da pasta sem as que o DJ tirou. */
            juce::Array<Photo> photos() const;
        };
    }
}
