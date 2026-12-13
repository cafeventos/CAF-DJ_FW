#include "ScrubSource.h"

namespace cafdj
{
void ScrubSource::setFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    active.store (false);
    pedido.store (-1.0);
    std::unique_ptr<juce::AudioFormatReader> r (file == juce::File() ? nullptr : formats.createReaderFor (file));

    const std::lock_guard<std::mutex> lendoAgora (leitura);      // espera o leitor largar o arquivo velho
    const juce::SpinLock::ScopedLockType sl (lock);
    reader = std::move (r);
    window.setSize (2, 0);
    windowStart = 0;
    fileRate = reader != nullptr && reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    lengthFrames = reader != nullptr ? reader->lengthInSamples : 0;
}

bool ScrubSource::precisaLer (double frame) const
{
    if (reader == nullptr)
        return false;

    const auto margin = (juce::int64) fileRate;     // recarrega quando chega a 1 segundo da borda
    const auto f = (juce::int64) frame;
    const int len = window.getNumSamples();

    if (len > 0 && f >= windowStart + margin && f < windowStart + len - margin)
        return false;

    if (len > 0 && ((windowStart == 0 && f < margin)
                    || (windowStart + len >= lengthFrames && f >= lengthFrames - margin)))
        return false;     // ja esta na ponta da faixa

    return true;
}

void ScrubSource::ensureWindow (double frame)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (! precisaLer (frame))
            return;
    }

    pedido.store (frame);
    lendo.store (true);
    leitor.notify();
}

void ScrubSource::Leitor::run()
{
    while (! threadShouldExit())
    {
        wait (-1);

        for (;;)
        {
            if (threadShouldExit())
                return;

            const double f = dono.pedido.exchange (-1.0);

            if (f < 0.0)
                break;

            const std::lock_guard<std::mutex> g (dono.leitura);

            if (dono.precisaLer (f))
                dono.leJanela (f);
        }

        dono.lendo.store (false);
    }
}

bool ScrubSource::esperaJanela (int maxMs)
{
    const auto fim = juce::Time::getMillisecondCounterHiRes() + maxMs;

    while (juce::Time::getMillisecondCounterHiRes() < fim)
    {
        if (! lendo.load() && pedido.load() < 0.0)
            return true;

        juce::Thread::sleep (5);
    }

    return false;
}

void ScrubSource::leJanela (double frame)
{
    if (reader == nullptr)
        return;

    const auto half = (juce::int64) (fileRate * windowSeconds * 0.5);
    const auto f = (juce::int64) frame;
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

void ScrubSource::startSpin (double speed, double resumeSpeed, double accel)
{
    spinStart.store (speed);
    spinEnd.store (resumeSpeed);
    spinAccel.store (juce::jmax (0.1, accel));
    spinDone.store (false);
    handoffFrame.store (-1.0);
    handed.store (false);
    spinning.store (true);
}

void ScrubSource::catchSpin()
{
    spinning.store (false);
    spinDone.store (false);
    target.store (position.load());
    lastPulseMs = juce::Time::getMillisecondCounterHiRes();
}

bool ScrubSource::readyToStop() const
{
    return active.load() && std::abs (target.load() - position.load()) < 2.0
           && juce::Time::getMillisecondCounterHiRes() - lastPulseMs >= idleStopMs;
}

double ScrubSource::finish (bool atTarget)
{
    active.store (false);
    spinning.store (false);
    spinDone.store (false);
    handoffFrame.store (-1.0);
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

    double p = position.load();
    const double baseStep = fileRate / deviceRate;

    // Disco solto girando (backspin): a velocidade muda sozinha, amostra por amostra, ate a normal.
    if (spinning.load())
    {
        if (! spinStarted)
        {
            velocity = spinStart.load() * baseStep;
            spinStarted = true;
        }

        const double end = spinEnd.load() * baseStep;
        const double accel = spinAccel.load() * baseStep / deviceRate;    // por amostra de saida
        const int len = window.getNumSamples();
        const int channels = juce::jmin (2, info.buffer->getNumChannels());
        const double last = (double) juce::jmax ((juce::int64) 0, lengthFrames - 1);
        const double handoff = handoffFrame.load();

        for (int i = 0; i < n; ++i)
        {
            // Chegou no ponto onde a faixa espera (ja tocando na velocidade normal): dali em diante o som
            // vem dela, no mesmo bloco, sem silencio no meio.
            if (handoff >= 0.0 && velocity >= end && p >= handoff)
            {
                position.store (p);
                target.store (p);
                spinning.store (false);
                active.store (false);
                handed.store (true);
                source.getNextAudioBlock (juce::AudioSourceChannelInfo (info.buffer, info.startSample + i, n - i));
                return;
            }

            const double idx = p - (double) windowStart;

            if (idx >= 0.0 && idx < len - 1)
            {
                const int i0 = (int) idx;
                const float frac = (float) (idx - i0);

                for (int ch = 0; ch < channels; ++ch)
                {
                    const float a = window.getSample (ch, i0), b = window.getSample (ch, i0 + 1);
                    info.buffer->setSample (ch, info.startSample + i, a + (b - a) * frac);
                }
            }

            p = juce::jlimit (0.0, last, p + velocity);
            // Para tras, o disco perde velocidade aos poucos; depois de parar, o motor o traz rapido a
            // velocidade normal (4 vezes mais rapido: sem aquele "vinil ligando" antes da musica).
            velocity = juce::jmin (end, velocity + (velocity < 0.0 ? accel : 4.0 * accel));
        }

        if (velocity >= end)
            spinDone.store (true);

        position.store (p);
        target.store (p);
        return;
    }

    spinStarted = false;
    const double t = target.load();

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
