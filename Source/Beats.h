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
        /** Grava o texto guardado como esta ("133.100;0.2500;auto3"): so para os testes imitarem uma
            analise feita por uma versao antiga. */
        void saveRawForTests (const juce::File& track, const juce::String& text);
        void shutdown();

        /** Analisa a faixa numa thread separada (SoundTouch BPMDetect) e chama o callback
            na thread da interface quando terminar (bpm 0 = nao conseguiu). */
        /** knownBpm > 0 (BPM da tag do arquivo): usa esse BPM e so procura onde caem as batidas. */
        void analyse (const juce::File& track, double knownBpm, std::function<void (TrackBeats)> done);

        /** A mesma analise, na hora (demora um pouco: nao usar na thread da interface). */
        TrackBeats analyseNow (const juce::File& track, double knownBpm = 0.0);

        /** Segundos (no tempo real) ate a proxima batida do grid, com a faixa na posicao 'position'
            (segundos da faixa) tocando a 'currentBpm'. Se acabou de passar uma batida (menos de
            'lateTolerance' segundos), devolve 0: tocar na hora ainda soa no tempo. -1 = sem grid. */
        double secondsToNextBeat (double position, const TrackBeats& beats, double currentBpm, double lateTolerance = 0.04);

        /** "128 BPM", "127,5 BPM". */
        juce::String bpmText (double bpm);
    }
}
