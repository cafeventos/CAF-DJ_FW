#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** O andamento e o grid de uma faixa: BPM original (sem o ajuste de tempo do deck)
        e a posicao de uma batida (ancora). As outras batidas ficam a cada 60/BPM segundos dali.
        Isso e o "grid": o metronomo toca exatamente nele. */
    struct TrackBeats
    {
        double bpm = 0.0;           // 0 = desconhecido
        double anchor = 0.0;        // segundos, uma batida qualquer da faixa
        bool fromTap = false;       // ajustado pelo DJ (tap, dobro, metade)

        bool known() const          { return bpm > 0.0; }
        double period() const       { return bpm > 0.0 ? 60.0 / bpm : 0.0; }
    };

    namespace Beats
    {
        /** Guardado por faixa em %APPDATA%\CAF-DJ\batidas.xml (as correcoes do DJ ficam). */
        bool load (const juce::File& track, TrackBeats& out);
        void save (const juce::File& track, const TrackBeats&);
        void shutdown();

        /** Analisa a faixa numa thread separada (SoundTouch BPMDetect) e chama o callback
            na thread da interface quando terminar (bpm 0 = nao conseguiu). */
        /** knownBpm > 0 (BPM da tag do arquivo): usa esse BPM e so procura onde caem as batidas. */
        void analyse (const juce::File& track, double knownBpm, std::function<void (TrackBeats)> done);

        /** A mesma analise, na hora (demora um pouco: nao usar na thread da interface). */
        TrackBeats analyseNow (const juce::File& track, double knownBpm = 0.0);

        /** "128 BPM", "127,5 BPM". */
        juce::String bpmText (double bpm);
    }
}
