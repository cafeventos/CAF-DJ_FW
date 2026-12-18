#pragma once

#include <JuceHeader.h>
#include <array>

namespace cafdj
{
    /** Os 10 hot cues de cada faixa (8 nos pads da controladora, 10 no teclado), guardados em %APPDATA%\CAF-DJ\hotcues.xml.
        Ao carregar a mesma faixa outro dia, os hot cues voltam. */
    namespace HotCues
    {
        constexpr int count = 10;
        using Set = std::array<double, count>;      // segundos; -1 = vazio

        Set load (const juce::File& track);
        void save (const juce::File& track, const Set& cues);
        void shutdown();

        /** Memory cues (0.81-beta5, como no rekordbox): pontos de referencia da faixa, sem limite e sem pad,
            separados dos hot cues. fim < 0 = ponto; fim > inicio = loop guardado. Ficam em memorias.xml,
            em ordem na musica. */
        struct Memoria { double inicio = 0.0, fim = -1.0; bool loop() const { return fim > inicio; } };
        using Memorias = std::vector<Memoria>;
        Memorias loadMemorias (const juce::File& track);
        void saveMemorias (const juce::File& track, const Memorias&);
    }
}
