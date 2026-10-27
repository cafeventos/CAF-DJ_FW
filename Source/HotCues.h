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
    }
}
