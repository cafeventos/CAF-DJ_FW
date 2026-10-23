#include "Sampler.h"
#include "Settings.h"

namespace cafdj
{
namespace
{
    Sampler* currentSampler = nullptr;
}

Sampler* Sampler::current()     { return currentSampler; }

Sampler::Sampler()
{
    currentSampler = this;
    formats.registerBasicFormats();
    diskThread.startThread (juce::Thread::Priority::high);
}

Sampler::~Sampler()
{
    if (currentSampler == this)
        currentSampler = nullptr;

    {
        const juce::SpinLock::ScopedLockType sl (lock);

        for (auto& s : sounds)
            if (s.stream != nullptr)
                s.stream->setSource (nullptr);
    }

    diskThread.stopThread (2000);
}

juce::File Sampler::folder() const
{
    return Settings::musicFolder().getChildFile ("Samples");
}

void Sampler::prepareSlot (Slot& s)
{
    if (s.stream != nullptr && preparedRate > 0.0)
        s.stream->prepareToPlay (preparedBlock, preparedRate);
}

int Sampler::reload()
{
    std::array<Slot, slots> fresh;
    int loaded = 0;

    const auto files = folderFiles();

    for (int i = 0; i < juce::jmin (slots, files.size()); ++i)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (files[i]));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            continue;

        auto& s = fresh[(size_t) i];
        s.name = files[i].getFileNameWithoutExtension();
        s.rate = reader->sampleRate;

        if (reader->lengthInSamples <= (juce::int64) (reader->sampleRate * memoryLimitSeconds))
        {
            // Curto: fica todo na memoria.
            s.audio.setSize (2, (int) reader->lengthInSamples);
            reader->read (&s.audio, 0, (int) reader->lengthInSamples, 0, true, true);
        }
        else
        {
            // Longo (playback): toca do disco, com leitura antecipada.
            const double rate = reader->sampleRate;
            s.mono = reader->numChannels == 1;
            s.reader = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
            s.stream = std::make_unique<juce::AudioTransportSource>();
            s.stream->setSource (s.reader.get(), 65536, &diskThread, rate, 2);
            prepareSlot (s);
        }

        ++loaded;
    }

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (sounds, fresh);
    }

    // Os sons antigos sao apagados aqui, fora da trava do audio.
    for (auto& s : fresh)
        if (s.stream != nullptr)
            s.stream->setSource (nullptr);

    return loaded;
}

void Sampler::releaseFiles()
{
    std::array<Slot, slots> empty;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (sounds, empty);
    }

    for (auto& s : empty)
        if (s.stream != nullptr)
            s.stream->setSource (nullptr);
}

juce::Array<juce::File> Sampler::folderFiles() const
{
    auto files = folder().findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                          "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.wma");
    std::sort (files.begin(), files.end(), [] (const juce::File& x, const juce::File& y)
               { return x.getFileName().compareNatural (y.getFileName()) < 0; });
    return files;
}

bool Sampler::isPlaying (int slot) const
{
    if (! hasSound (slot))
        return false;

    const auto& s = sounds[(size_t) slot];
    return s.stream != nullptr ? s.stream->isPlaying() : s.position >= 0.0;
}

void Sampler::toggle (int slot)
{
    if (isPlaying (slot))
        stop (slot);
    else
        trigger (slot);
}

bool Sampler::hasSound (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) && sounds[(size_t) slot].loaded();
}

juce::String Sampler::nameOf (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) ? sounds[(size_t) slot].name : juce::String();
}

void Sampler::trigger (int slot)
{
    if (! hasSound (slot))
        return;

    auto& s = sounds[(size_t) slot];

    if (s.stream != nullptr)
    {
        s.stream->setPosition (0.0);
        s.stream->start();
        return;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    s.position = 0.0;
}

void Sampler::stop (int slot)
{
    if (! juce::isPositiveAndBelow (slot, slots))
        return;

    auto& s = sounds[(size_t) slot];

    if (s.stream != nullptr)
    {
        s.stream->stop();
        return;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    s.position = -1.0;
}

void Sampler::prepareToPlay (int blockSize, double sampleRate)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    preparedBlock = juce::jmax (64, blockSize);
    preparedRate = sampleRate;
    streamBuffer.setSize (2, preparedBlock * 2);

    for (auto& s : sounds)
        prepareSlot (s);
}

void Sampler::mixInto (juce::AudioBuffer<float>& out, int start, int n, int channels, double deviceRate)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked() || deviceRate <= 0.0)
        return;

    for (auto& s : sounds)
    {
        // Som longo: vem do disco.
        if (s.stream != nullptr)
        {
            if (! s.stream->isPlaying() || preparedRate <= 0.0)
                continue;

            if (streamBuffer.getNumSamples() < n)
                streamBuffer.setSize (2, n, false, false, true);

            juce::AudioSourceChannelInfo info (&streamBuffer, 0, n);
            s.stream->getNextAudioBlock (info);

            for (int ch = 0; ch < juce::jmin (2, channels); ++ch)
                out.addFrom (ch, start, streamBuffer, s.mono ? 0 : ch, 0, n, gain);

            continue;
        }

        if (s.position < 0.0)
            continue;

        const int len = s.audio.getNumSamples();
        const double step = s.rate / deviceRate;

        for (int i = 0; i < n; ++i)
        {
            const int i0 = (int) s.position;

            if (i0 + 1 >= len)
            {
                s.position = -1.0;
                break;
            }

            const float frac = (float) (s.position - i0);

            for (int ch = 0; ch < juce::jmin (2, channels); ++ch)
            {
                const float a = s.audio.getSample (ch, i0), b = s.audio.getSample (ch, i0 + 1);
                out.addSample (ch, start + i, (a + (b - a) * frac) * gain);
            }

            s.position += step;
        }
    }
}
}
