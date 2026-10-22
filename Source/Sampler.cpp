#include "Sampler.h"
#include "Settings.h"

namespace cafdj
{
Sampler::Sampler()
{
    formats.registerBasicFormats();
}

juce::File Sampler::folder() const
{
    return Settings::musicFolder().getChildFile ("Samples");
}

int Sampler::reload()
{
    std::array<Slot, slots> fresh;
    int loaded = 0;

    auto files = folder().findChildFiles (juce::File::findFiles, false, "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.wma");
    std::sort (files.begin(), files.end(), [] (const juce::File& x, const juce::File& y)
               { return x.getFileName().compareNatural (y.getFileName()) < 0; });

    for (int i = 0; i < juce::jmin (slots, files.size()); ++i)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (files[i]));

        // Sons de ate 30 segundos (vinhetas); arquivos maiores ficam de fora.
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) (reader->sampleRate * 30.0))
            continue;

        auto& s = fresh[(size_t) i];
        s.audio.setSize (2, (int) reader->lengthInSamples);
        reader->read (&s.audio, 0, (int) reader->lengthInSamples, 0, true, true);
        s.rate = reader->sampleRate;
        s.name = files[i].getFileNameWithoutExtension();
        ++loaded;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    sounds = std::move (fresh);
    return loaded;
}

bool Sampler::hasSound (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) && sounds[(size_t) slot].audio.getNumSamples() > 0;
}

juce::String Sampler::nameOf (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) ? sounds[(size_t) slot].name : juce::String();
}

void Sampler::trigger (int slot)
{
    if (! hasSound (slot))
        return;

    const juce::SpinLock::ScopedLockType sl (lock);
    sounds[(size_t) slot].position = 0.0;
}

void Sampler::stop (int slot)
{
    if (! juce::isPositiveAndBelow (slot, slots))
        return;

    const juce::SpinLock::ScopedLockType sl (lock);
    sounds[(size_t) slot].position = -1.0;
}

void Sampler::mixInto (juce::AudioBuffer<float>& out, int start, int n, int channels, double deviceRate)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked() || deviceRate <= 0.0)
        return;

    for (auto& s : sounds)
    {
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
