#pragma once

#include <JuceHeader.h>
#include <atomic>

namespace cafdj
{
    /** Leitura antecipada da faixa (no lugar do BufferingAudioSource do JUCE).

        No do JUCE, a thread de disco segura a mesma trava que o audio usa enquanto le e decodifica o
        arquivo. Se o disco demora (HD ocupado, antivirus, pendrive, MP3 sendo procurado), o audio fica
        esperando a leitura: o som trava por centenas de milissegundos e, como os botoes de Play e Cue
        tambem esperam o audio, a tela trava junto.

        Aqui a leitura e feita fora da trava, num buffer separado; a trava so cobre a copia (microssegundos).
        Se o disco atrasar, o deck fica em silencio naquele instante, mas o resto (outro deck, sampler,
        voz, tela) continua. Cada leitura demorada fica anotada para o lentidao.txt. */
    class ReadAheadSource : public juce::PositionableAudioSource,
                            private juce::TimeSliceClient
    {
    public:
        ReadAheadSource (juce::PositionableAudioSource* source, juce::TimeSliceThread& thread,
                         int bufferSizeSamples, int numChannels);
        ~ReadAheadSource() override;

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

        void setNextReadPosition (juce::int64 newPosition) override;
        juce::int64 getNextReadPosition() const override;
        juce::int64 getTotalLength() const override     { return source->getTotalLength(); }
        bool isLooping() const override                 { return source->isLooping(); }

        /** Leitura do disco mais demorada desde a ultima consulta (ms, 0 = nenhuma passou de 200 ms).
            Vale para todos os decks. */
        static double takeSlowRead()                    { return slowRead().exchange (0.0); }
        /** Vezes em que o deck tocou e o disco ainda nao tinha entregue o trecho (som falhou). */
        static int diskMisses()                         { return misses().load(); }
        static void resetDiskMisses()                   { misses().store (0); }

    private:
        juce::Range<int> validRange (int numSamples) const;
        bool readNextChunk();
        void readSection (juce::int64 start, int length, int bufferOffset);
        int useTimeSlice() override;

        static std::atomic<double>& slowRead()          { static std::atomic<double> v { 0.0 }; return v; }
        static std::atomic<int>& misses()               { static std::atomic<int> v { 0 }; return v; }

        juce::PositionableAudioSource* source;
        juce::TimeSliceThread& backgroundThread;
        const int samplesToBuffer, channels;
        juce::AudioBuffer<float> buffer, scratch;
        juce::CriticalSection copyLock, rangeLock;
        juce::int64 validStart = 0, validEnd = 0;
        std::atomic<juce::int64> nextPlayPos { 0 };
        double rate = 0.0;
        bool wasLooping = false, prepared = false;
        int missStreak = 0;     // so na thread do audio
        int sinceSeek = 0;      // amostras tocadas desde o ultimo pulo (so na thread do audio)
        std::atomic<bool> seeked { false };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReadAheadSource)
    };
}
