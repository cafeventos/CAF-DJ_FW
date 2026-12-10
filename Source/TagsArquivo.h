#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Ler e gravar as tags do proprio arquivo da faixa, com a TagLib (editor de tags, 0.80).
        Ate a 0.79 o CAF-DJ so lia (Tags.cpp, BPM e tom). Agora grava, entao com cuidado:
        - so os oito campos do editor mudam; as outras tags do arquivo (capa, ReplayGain, as do
          rekordbox e do Serato...) ficam como estavam;
        - MP3 (e a tag ID3 dentro do WAV e do AIFF) gravado em ID3v2.3, que o Explorador do Windows e os
          programas de DJ mais antigos leem; a TagLib gravaria 2.4 por padrao;
        - depois de gravar, le de novo e confere: se nao bate, devolve o problema.
        Sem copia da faixa (decisao do DJ, 10/12): quem chama garante que a faixa esta parada. */
    namespace TagsArquivo
    {
        struct Campos
        {
            juce::String titulo, artista, album, genero, comentario, tom;
            int ano = 0;            // 0 = sem ano
            double bpm = 0.0;       // 0 = sem BPM

            bool operator== (const Campos&) const = default;
        };

        /** MP3, M4A (e MP4/AAC), WAV, AIFF, FLAC e OGG. */
        bool formatoSuportado (const juce::File& faixa);

        /** Le os campos. false = arquivo que a TagLib nao abre (formato sem suporte ou com defeito). */
        bool ler (const juce::File& faixa, Campos& campos);

        /** Grava os campos (texto vazio, ano 0 e BPM 0 apagam o campo). Devolve vazio se deu certo, ou o
            motivo do problema, para o registro de eventos. */
        juce::String gravar (const juce::File& faixa, const Campos& campos);

        /** O BPM como vai no arquivo: "132" quando e inteiro, "123.35" quando nao. */
        juce::String textoDoBpm (double bpm);
    }
}
