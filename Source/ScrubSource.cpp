#include "ScrubSource.h"

namespace cafdj
{
void ScrubSource::setFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    active.store (false);
    std::unique_ptr<juce::AudioFormatReader> r (file == juce::File() ? nullptr : formats.createReaderFor (file));

    const juce::SpinLock::ScopedLockType sl (lock);
    reader = std::move (r);
    window.setSize (2, 0);
    windowStart = 0;
    fileRate = reader != nullptr && reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    lengthFrames = reader != nullptr ? reader->lengthInSamples : 0;
}

void ScrubSource::ensureWindow (double frame)
{
    if (reader == nullptr)
        return;

    const auto half = (juce::int64) (fileRate * windowSeconds * 0.5);
    const auto margin = (juce::int64) fileRate;     // recarrega quando chega a 1 segundo da borda
    const auto f = (juce::int64) frame;

    if (window.getNumSamples() > 0 && f >= windowStart + margin && f < windowStart + window.getNumSamples() - margin)
        return;

    if (window.getNumSamples() > 0 && ((windowStart == 0 && f < margin)
                                       || (windowStart + window.getNumSamples() >= lengthFrames && f >= lengthFrames - margin)))
        return;     // ja esta na ponta da faixa

    // Le fora da trava (o som segue; no maximo um bloco sai mudo durante a troca).
    const auto start = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, lengthFrames - 1), f - half);
    const auto count = (int) juce::jmin (half * 2, lengthFrames - start);
    juce::AudioBuffer<float> fresh (2, juce::jmax (1, count));
    fresh.clear();

    if (count > 0)
    {
        reader->read (&fresh, 0, count, start, true, true);

        if (reader->numChannels == 1)
            fresh.copyFrom (1, 0, fresh, 0, 0, count);
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    std::swap (window, fresh);
    windowStart = start;
}

void ScrubSource::begin (double seconds)
{
    const double frame = juce::jlimit (0.0, (double) juce::jmax ((juce::int64) 0, lengthFrames - 1), seconds * fileRate);
    ensureWindow (frame);
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        velocity = 0.0;
    }
    position.store (frame);
    target.store (frame);
    lastPulseMs = juce::Time::getMillisecondCounterHiRes();
    active.store (true);
}

void ScrubSource::moveTarget (double deltaSeconds)
{
    const double t = juce::jlimit (0.0, (double) juce::jmax ((juce::int64) 0, lengthFrames - 1),
                                   target.load() + deltaSeconds * fileRate);
    target.store (t);
    lastPulseMs = juce::Time::getMillisecondCounterHiRes();
    ensureWindow (t);
    ensureWindow (position.load());
}

bool ScrubSource::readyToStop() const
{
    return active.load() && std::abs (target.load() - position.load()) < 2.0
           && juce::Time::getMillisecondCounterHiRes() - lastPulseMs >= idleStopMs;
}

double ScrubSource::finish (bool atTarget)
{
    active.store (false);
    return (atTarget ? target.load() : position.load()) / fileRate;
}

void ScrubSource::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    source.prepareToPlay (samplesPerBlockExpected, sampleRate);
    deviceRate = sampleRate > 0.0 ? sampleRate : 44100.0;
}

void ScrubSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    if (! active.load())
    {
        source.getNextAudioBlock (info);
        return;
    }

    info.clearActiveBufferRegion();
    const juce::SpinLock::ScopedTryLockType sl (lock);
    const int n = info.numSamples;

    if (! sl.isLocked() || window.getNumSamples() < 2 || n <= 0)
        return;

    const double t = target.load();
    double p = position.load();
    const double baseStep = fileRate / deviceRate;

    // A velocidade vai atras do alvo como o disco sob a mao: a distancia que falta e percorrida em
    // cerca de 60 ms (e nao num bloco so, que soava em "pedacinhos"). Ate 6 vezes a velocidade normal.
    // Dentro do bloco, a velocidade muda aos poucos (sem degrau no som).
    if (std::abs (t - p) < 1.0)
    {
        velocity = 0.0;
        position.store (t);
        return;     // chegou: silencio
    }

    const double startVelocity = velocity;
    double wanted = (t - p) / (followSeconds * deviceRate);
    wanted = juce::jlimit (-maxSpeed * baseStep, maxSpeed * baseStep, wanted);

    // No fim do caminho, nao se arrasta para sempre: no minimo um quarto da velocidade normal.
    if (std::abs (wanted) < 0.25 * baseStep)
        wanted = (t > p ? 0.25 : -0.25) * baseStep;
    const double endVelocity = 0.5 * startVelocity + 0.5 * wanted;
    velocity = endVelocity;

    const int len = window.getNumSamples();
    const int channels = juce::jmin (2, info.buffer->getNumChannels());

    double moved = 0.0;

    for (int i = 0; i < n; ++i)
    {
        const double v = startVelocity + (endVelocity - startVelocity) * (double) i / (double) n;
        const double idx = p + moved - (double) windowStart;
        moved += v;

        if (idx < 0.0 || idx >= len - 1)
            continue;

        const int i0 = (int) idx;
        const float frac = (float) (idx - i0);

        for (int ch = 0; ch < channels; ++ch)
        {
            const float a = window.getSample (ch, i0), b = window.getSample (ch, i0 + 1);
            info.buffer->setSample (ch, info.startSample + i, a + (b - a) * frac);
        }
    }

    p = juce::jlimit (0.0, (double) juce::jmax ((juce::int64) 0, lengthFrames - 1), p + moved);

    // Nao passa do alvo.
    if ((velocity > 0.0 && p > t) || (velocity < 0.0 && p < t))
        p = t;

    position.store (p);
}
}
