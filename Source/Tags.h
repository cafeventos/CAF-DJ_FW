#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** BPM e tom gravados no proprio arquivo (como a Beatport, o Rekordbox e o Mixed In Key fazem).
        Le: ID3v2 (MP3, e tambem WAV e AIFF com tag ID3) e comentarios Vorbis (FLAC). */
    struct TrackTags
    {
        double bpm = 0.0;           // 0 = sem tag
        juce::String key;           // como esta no arquivo: "Am", "A min", "8A", "F#m"...
    };

    namespace Tags
    {
        TrackTags read (const juce::File& track);

        /** Tom em portugues e na roda Camelot: "Lá menor, 8A". Vazio se nao reconhecer. */
        /** "Lá menor, 8A". shift: semitons a somar (Modo Tom). */
        juce::String keyForSpeech (const juce::String& key, int shift = 0);
    }
}
