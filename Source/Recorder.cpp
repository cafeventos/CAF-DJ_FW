#include "Recorder.h"

namespace cafdj
{
Recorder::Recorder()
{
    diskThread.startThread (juce::Thread::Priority::normal);
}

Recorder::~Recorder()
{
    stop();
    diskThread.stopThread (4000);
}

juce::String Recorder::fileNameFor (const juce::Time& t)
{
    return "CAF-DJ " + t.formatted ("%Y-%m-%d %H-%M-%S") + ".wav";
}

bool Recorder::start (const juce::File& folder, double sampleRate, bool waitForPlay)
{
    if (state.load() != State::idle)
        return true;

    folder.createDirectory();
    auto target = folder.getChildFile (fileNameFor (juce::Time::getCurrentTime()));
    target = target.getNonexistentSibling();

    std::unique_ptr<juce::OutputStream> stream (target.createOutputStream());

    if (stream == nullptr)
        return false;

    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    juce::WavAudioFormat wav;
    auto options = juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24);
    auto w = wav.createWriterFor (stream, options);

    if (w == nullptr)
    {
        target.deleteFile();
        return false;
    }

    {
        const juce::ScopedLock sl (writerLock);
        // Fila de uns 3 segundos entre o som e o disco.
        writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), diskThread, 1 << 17);
    }

    file = target;
    samples.store (0);
    dropped.store (0);
    state.store (waitForPlay ? State::waiting : State::recording);
    return true;
}

juce::File Recorder::stop()
{
    if (state.load() == State::idle)
        return {};

    const bool recordedSomething = samples.load() > 0;
    state.store (State::idle);

    {
        // O destrutor do ThreadedWriter grava o resto da fila e fecha o arquivo.
        const juce::ScopedLock sl (writerLock);
        writer.reset();
    }

    if (! recordedSomething)
    {
        file.deleteFile();
        return {};
    }

    return file;
}

double Recorder::seconds() const
{
    return (double) samples.load() / rate;
}

void Recorder::process (const juce::AudioBuffer<float>& master, int numSamples, bool anyDeckPlaying)
{
    auto s = state.load();

    if (s == State::idle || numSamples <= 0)
        return;

    if (s == State::waiting)
    {
        if (! anyDeckPlaying)
            return;

        state.store (State::recording);
    }

    // So tenta: se o stop() estiver fechando o arquivo, este bloco fica de fora (nao trava o som).
    const juce::ScopedTryLock sl (writerLock);

    if (! sl.isLocked() || writer == nullptr)
        return;

    const float* channels[2] = { master.getReadPointer (0), master.getReadPointer (juce::jmin (1, master.getNumChannels() - 1)) };

    if (writer->write (channels, numSamples))
        samples.fetch_add (numSamples);
    else
        dropped.fetch_add (1);
}
}
