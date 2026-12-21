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
        juce::String year;          // "1993" (0.75-beta4), vazio sem tag
    };

    namespace Tags
    {
        TrackTags read (const juce::File& track);

        /** O tom do jeito escolhido na guia Avisos (Settings::keyFormat): "8A", "Lá menor", "A menor" ou
            "Lá menor, 8A" (ambas, tambem com "Nao informar": quem pergunta quer saber). shift: semitons a
            somar (Modo Tom). Vazio se nao reconhecer. */
        juce::String keyForSpeech (const juce::String& key, int shift = 0);
        /** Nota (0 = Do) e modo do tom da tag ("Am", "8A", "F#m"...); false se nao entende (0.81-beta7, Key Sync). */
        bool keyNote (const juce::String& key, int& note, bool& minor);
        /** O mesmo, num formato dado (testes). */
        juce::String keyForSpeech (const juce::String& key, int shift, int format);
        /** O ano de uma data de tag ("1993", "1993-05-01", "05/1993"): 4 algarismos entre 1900 e 2100. */
        juce::String yearOf (const juce::String& tagValue);
    }
}
