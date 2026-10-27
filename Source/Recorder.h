#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Gravacao do que sai no master (as caixas), em WAV de 24 bits, na taxa da placa.

        Com "esperar o Play" ligado, start() so prepara o arquivo: a gravacao comeca de verdade
        no primeiro bloco de som com um deck tocando (como no MallMuzik).

        O audio entra por process(), na thread do som; o disco e escrito em outra thread
        (ThreadedWriter), para a gravacao nunca picotar o som. */
    class Recorder
    {
    public:
        enum class State { idle, waiting, recording };

        Recorder();
        ~Recorder();

        /** Comeca (ou fica esperando o Play). false = nao conseguiu criar o arquivo. */
        bool start (const juce::File& folder, double sampleRate, bool waitForPlay);
        /** Para e fecha o arquivo. Devolve o arquivo (vazio se nada foi gravado: o arquivo e apagado). */
        juce::File stop();

        State getState() const              { return state.load(); }
        double seconds() const;
        juce::File currentFile() const      { return file; }
        /** Blocos que nao couberam na fila do disco (disco lento demais). */
        int droppedBlocks() const           { return dropped.load(); }

        /** Na thread do som: o master pronto (depois do limitador). */
        void process (const juce::AudioBuffer<float>& master, int numSamples, bool anyDeckPlaying);

        /** "CAF-DJ 2026-10-27 11-15-00.wav" */
        static juce::String fileNameFor (const juce::Time&);

    private:
        juce::TimeSliceThread diskThread { "CAF-DJ gravacao" };
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        juce::CriticalSection writerLock;
        std::atomic<State> state { State::idle };
        std::atomic<juce::int64> samples { 0 };
        std::atomic<int> dropped { 0 };
        double rate = 44100.0;
        juce::File file;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Recorder)
    };
}
