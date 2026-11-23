#include "ReadAhead.h"

namespace cafdj
{
namespace
{
    constexpr int maxChunk = 2048;      // amostras lidas por vez (como no JUCE)
}

ReadAheadSource::ReadAheadSource (juce::PositionableAudioSource* s, juce::TimeSliceThread& thread,
                                  int bufferSizeSamples, int numChannels)
    : source (s), backgroundThread (thread),
      samplesToBuffer (juce::jmax (4096, bufferSizeSamples)), channels (juce::jmax (1, numChannels))
{
    jassert (source != nullptr);
}

ReadAheadSource::~ReadAheadSource()
{
    releaseResources();
}

void ReadAheadSource::prepareToPlay (int samplesPerBlockExpected, double newRate)
{
    const int needed = juce::jmax (samplesPerBlockExpected * 2, samplesToBuffer);

    if (prepared && juce::approximatelyEqual (newRate, rate) && needed == buffer.getNumSamples())
        return;

    backgroundThread.removeTimeSliceClient (this);     // espera a leitura em andamento terminar

    prepared = true;
    rate = newRate;
    source->prepareToPlay (samplesPerBlockExpected, newRate);

    {
        const juce::ScopedLock cl (copyLock);
        buffer.setSize (channels, needed);
        buffer.clear();
        scratch.setSize (channels, maxChunk + 8);
    }

    {
        const juce::ScopedLock sl (rangeLock);
        validStart = validEnd = 0;
    }

    backgroundThread.addTimeSliceClient (this);

    // Um quarto de segundo pronto antes de tocar (no maximo 1 s esperando um disco lento).
    const auto until = juce::Time::getMillisecondCounter() + 1000;

    for (;;)
    {
        {
            const juce::ScopedLock sl (rangeLock);

            if (validEnd - validStart >= juce::jmin ((int) newRate / 4, buffer.getNumSamples() / 2))
                break;
        }

        if (juce::Time::getMillisecondCounter() > until)
            break;

        backgroundThread.moveToFrontOfQueue (this);
        juce::Thread::sleep (5);
    }
}

void ReadAheadSource::releaseResources()
{
    prepared = false;
    backgroundThread.removeTimeSliceClient (this);

    {
        const juce::ScopedLock cl (copyLock);
        buffer.setSize (channels, 0);
    }

    {
        const juce::ScopedLock sl (rangeLock);
        validStart = validEnd = 0;
    }

    source->releaseResources();
}

juce::Range<int> ReadAheadSource::validRange (int numSamples) const
{
    const juce::ScopedLock sl (rangeLock);
    const auto pos = nextPlayPos.load();

    return { (int) (juce::jlimit (validStart, validEnd, pos) - pos),
             (int) (juce::jlimit (validStart, validEnd, pos + numSamples) - pos) };
}

void ReadAheadSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    const auto range = validRange (info.numSamples);
    const int start = range.getStart(), end = range.getEnd();

    // O disco ainda nao entregou este trecho (dentro da faixa): conta, se durar mais que uns blocos.
    // Logo depois de um pulo (Cue, hot cue, jog) e normal o primeiro pedaco demorar um pouco: so
    // conta o que falta com a musica ja correndo (mais de 0,3 s depois do pulo), que e o disco lento.
    if (seeked.exchange (false))
    {
        sinceSeek = 0;
        holding = true;
        heldSamples = 0;
    }

    // Logo depois de um pulo (hot cue, Cue), o trecho novo pode ainda nao ter saido do disco: o MP3
    // precisa ser percorrido ate o ponto, e num HD ocupado isso leva de alguns a dezenas de ms.
    // Antes, o deck tocava silencio e ANDAVA: quando o som chegava, ja estava depois do ponto marcado
    // - o comeco do kick ficava para tras, e so as vezes (dependia do disco), que era o "hot cue um
    // pouco fora do ponto, intermitente" do DJ. Agora o deck espera no ponto: o som sai uns
    // milissegundos depois, mas comeca exatamente onde o DJ marcou.
    if (holding)
    {
        if (start == 0 && end > 0)
        {
            holding = false;
            seekWaitMs.store (rate > 0.0 ? heldSamples * 1000.0 / rate : 0.0);
            seekGaveUp.store (false);

            if (heldSamples > 0)
                waitedCount.fetch_add (1);

            // Mais de 0,2 s mudo depois do pulo o DJ ouve: conta como falha do disco no diagnostico.
            if (rate > 0.0 && heldSamples > (int) (rate * 0.2))
                misses().fetch_add (1);
        }
        else if (rate > 0.0 && heldSamples < (int) (rate * maxSeekWaitSeconds) && nextPlayPos.load() < getTotalLength())
        {
            info.clearActiveBufferRegion();
            heldSamples += info.numSamples;
            return;     // nao anda: o proximo bloco pede o mesmo ponto
        }
        else
        {
            // O disco demorou demais: segue andando, como antes (o deck nao fica mudo para sempre).
            holding = false;
            seekWaitMs.store (rate > 0.0 ? heldSamples * 1000.0 / rate : 0.0);
            seekGaveUp.store (true);
            gaveUpCount.fetch_add (1);
            misses().fetch_add (1);
        }
    }

    sinceSeek = juce::jmin (sinceSeek + info.numSamples, 1 << 30);
    const bool settled = rate > 0.0 && sinceSeek > (int) (rate * 0.3);

    if (end - start < info.numSamples && nextPlayPos.load() < getTotalLength() && settled)
    {
        if (++missStreak == 4)
            misses().fetch_add (1);
    }
    else
    {
        missStreak = 0;
    }

    if (start >= end)
    {
        info.clearActiveBufferRegion();
        nextPlayPos += info.numSamples;
        return;
    }

    const juce::ScopedLock cl (copyLock);      // a outra thread so segura isto para copiar
    const int size = buffer.getNumSamples();

    if (size <= 0)
    {
        info.clearActiveBufferRegion();
        nextPlayPos += info.numSamples;
        return;
    }

    if (start > 0)
        info.buffer->clear (info.startSample, start);

    if (end < info.numSamples)
        info.buffer->clear (info.startSample + end, info.numSamples - end);

    const auto pos = nextPlayPos.load();

    for (int ch = juce::jmin (channels, info.buffer->getNumChannels()); --ch >= 0;)
    {
        const int from = (int) ((start + pos) % size);
        const int to = (int) ((end + pos) % size);

        if (from < to)
        {
            info.buffer->copyFrom (ch, info.startSample + start, buffer, ch, from, end - start);
        }
        else
        {
            const int first = size - from;
            info.buffer->copyFrom (ch, info.startSample + start, buffer, ch, from, first);
            info.buffer->copyFrom (ch, info.startSample + start + first, buffer, ch, 0, (end - start) - first);
        }
    }

    nextPlayPos += info.numSamples;
}

juce::int64 ReadAheadSource::getNextReadPosition() const
{
    const auto pos = nextPlayPos.load();
    const auto total = source->getTotalLength();

    return (source->isLooping() && pos > 0 && total > 0) ? pos % total : pos;
}

void ReadAheadSource::setNextReadPosition (juce::int64 newPosition)
{
    {
        const juce::ScopedLock sl (rangeLock);
        nextPlayPos = newPosition;
    }

    seeked.store (true);

    backgroundThread.moveToFrontOfQueue (this);
}

bool ReadAheadSource::readNextChunk()
{
    juce::int64 newStart, newEnd, readStart = 0, readEnd = 0;
    int size = 0;

    {
        const juce::ScopedLock sl (rangeLock);
        size = buffer.getNumSamples();

        if (size <= 0)
            return false;

        if (wasLooping != isLooping())
        {
            wasLooping = isLooping();
            validStart = validEnd = 0;
        }

        newStart = juce::jmax ((juce::int64) 0, nextPlayPos.load());
        newEnd = newStart + size - 4;

        if (newStart < validStart || newStart >= validEnd)
        {
            // Pulou para fora do que estava lido: comeca de novo dali.
            newEnd = juce::jmin (newEnd, newStart + maxChunk);
            readStart = newStart;
            readEnd = newEnd;
            validStart = validEnd = 0;
        }
        else if (std::abs ((int) (newStart - validStart)) > 512 || std::abs ((int) (newEnd - validEnd)) > 512)
        {
            newEnd = juce::jmin (newEnd, validEnd + maxChunk);
            readStart = validEnd;
            readEnd = newEnd;
            validStart = newStart;
            validEnd = juce::jmin (validEnd, newEnd);
        }
    }

    if (readStart == readEnd)
        return false;

    const int from = (int) (readStart % size);
    const int to = (int) (readEnd % size);

    if (from < to)
    {
        readSection (readStart, (int) (readEnd - readStart), from);
    }
    else
    {
        const int first = size - from;
        readSection (readStart, first, from);
        readSection (readStart + first, (int) (readEnd - readStart) - first, 0);
    }

    {
        const juce::ScopedLock sl (rangeLock);
        validStart = newStart;
        validEnd = newEnd;
    }

    return true;
}

void ReadAheadSource::readSection (juce::int64 start, int length, int bufferOffset)
{
    if (length <= 0)
        return;

    // Le e decodifica SEM trava: o audio continua tocando o que ja esta no buffer.
    const double t0 = juce::Time::getMillisecondCounterHiRes();

    if (source->getNextReadPosition() != start)
        source->setNextReadPosition (start);

    juce::AudioSourceChannelInfo info (&scratch, 0, length);
    source->getNextAudioBlock (info);

    const double took = juce::Time::getMillisecondCounterHiRes() - t0;

    if (took >= 200.0 && took > slowRead().load())
        slowRead().store (took);

    // So a copia e feita com a trava (microssegundos).
    const juce::ScopedLock cl (copyLock);

    if (bufferOffset + length > buffer.getNumSamples())
        return;     // o buffer mudou de tamanho enquanto lia

    for (int ch = 0; ch < channels; ++ch)
        buffer.copyFrom (ch, bufferOffset, scratch, ch, 0, length);
}

int ReadAheadSource::useTimeSlice()
{
    return readNextChunk() ? 1 : 100;
}
}
