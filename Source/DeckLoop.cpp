#include "DeckLoop.h"
#include <map>

namespace cafdj
{
namespace
{
    /** Quantas amostras o leitor da faixa (AudioTransportSource) informa a frente do som que de fato sai.
        O conversor de taxa dele guarda umas amostras de reserva: a posicao informada ja conta com elas.
        Medido uma vez para cada par de taxas (arquivo e placa), tocando uma rampa pelo mesmo caminho. */
    int transportLag (double fileRate, double deviceRate)
    {
        static juce::CriticalSection cs;
        static std::map<std::pair<int, int>, int> cache;
        const juce::ScopedLock sl (cs);
        const auto key = std::make_pair (juce::roundToInt (fileRate), juce::roundToInt (deviceRate));

        if (auto it = cache.find (key); it != cache.end())
            return it->second;

        constexpr int block = 512;
        juce::AudioBuffer<float> ramp (2, juce::roundToInt (fileRate));      // cada amostra guarda o proprio indice

        for (int i = 0; i < ramp.getNumSamples(); ++i)
        {
            ramp.setSample (0, i, (float) i);
            ramp.setSample (1, i, (float) i);
        }

        juce::MemoryAudioSource memorySource (ramp, false, false);
        juce::AudioTransportSource t;
        t.setSource (&memorySource, 0, nullptr, fileRate, 2);
        t.prepareToPlay (block, deviceRate);
        t.setPosition (0.1);
        t.start();

        const double ratio = fileRate / deviceRate;       // amostras do arquivo por amostra da placa
        juce::AudioBuffer<float> out (2, block);
        double sum = 0.0;
        int count = 0;

        for (int b = 0; b < 40; ++b)
        {
            out.clear();
            juce::AudioSourceChannelInfo info (&out, 0, block);
            t.getNextAudioBlock (info);

            if (b < 8)
                continue;                                 // o conversor ainda esquentando

            const double next = (double) out.getSample (0, block - 1) / ratio + 1.0;   // a proxima amostra, em amostras da placa
            sum += (double) t.getNextReadPosition() - next;
            ++count;
        }

        // Sem t.stop() (0.78-beta3): o stop() do JUCE espera o audio confirmar que parou, ate 500 vezes
        // 2 ms, e este transporte de medida nao esta ligado a placa: ninguem confirma. No Windows cada
        // espera de 2 ms dura mais, e a janela ficou 1,2 s parada no primeiro loop (notebook do DJ, 10/12
        // 09:58, Ctrl+4). Soltar a fonte basta.
        t.setSource (nullptr);

        const int lag = juce::jlimit (0, 64, count > 0 ? juce::roundToInt (sum / count) : 0);
        cache[key] = lag;
        return lag;
    }
}

DeckLoop::DeckLoop (juce::AudioTransportSource& t, juce::AudioFormatManager& f)
    : transport (t), formats (f)
{
}

DeckLoop::~DeckLoop()
{
    // Na saida do programa: espera a leitura em andamento terminar (sem matar a thread no meio dela).
    warmer.signalThreadShouldExit();
    warmer.notify();
    warmer.stopThread (-1);
}

void DeckLoop::Warmer::run()
{
    int feita = 0;

    while (! threadShouldExit())
    {
        juce::File alvo;
        int geracao = 0;
        {
            const juce::ScopedLock pl (owner.pedidoLock);
            alvo = owner.pedido;
            geracao = owner.pedidoGeracao;
        }

        if (geracao == feita)
        {
            wait (-1);      // ate o proximo setFile (ou a saida)
            continue;
        }

        feita = geracao;

        if (alvo == juce::File())
            continue;

        // Leitor so desta thread: nenhuma trava enquanto o arquivo e percorrido (no MP3 demora).
        std::unique_ptr<juce::AudioFormatReader> reader (owner.formats.createReaderFor (alvo));

        if (reader == nullptr || threadShouldExit())
            continue;

        if (reader->lengthInSamples >= 8192)
        {
            // Ler um pedacinho perto do fim faz o leitor do MP3 conhecer o arquivo inteiro.
            juce::AudioBuffer<float> tiny ((int) juce::jmax (1u, reader->numChannels), 16);
            reader->read (&tiny, 0, 16, reader->lengthInSamples - 4096, true, true);
        }

        bool aindaEhEla = false;
        {
            const juce::ScopedLock pl (owner.pedidoLock);
            aindaEhEla = owner.pedidoGeracao == geracao;
        }

        if (aindaEhEla && ! threadShouldExit())
        {
            const juce::ScopedLock rl (owner.readerLock);

            if (owner.loopReader == nullptr && owner.file == alvo)
                owner.loopReader = std::move (reader);
        }

        // Se a faixa mudou (ou o loop ja abriu o dele), o leitor velho e apagado aqui, fora das travas.
    }
}

void DeckLoop::prepareToPlay (int blockSize, double sampleRate)
{
    transport.prepareToPlay (blockSize, sampleRate);

    const juce::SpinLock::ScopedLockType sl (lock);

    if (std::abs (sampleRate - rate) > 0.5)
    {
        // Mudou a taxa da placa: o trecho guardado nao serve mais.
        armed = wrapping = exiting = closePending = false;
        memLength = 0;
        startSample = endSample = 0;
    }

    rate = sampleRate;
    scratch.setSize (2, 4096);
    pending.setSize (2, juce::jmax (8192, blockSize * 4));
    pendingLength = pendingPos = 0;
    publish();
}

void DeckLoop::releaseResources()
{
    transport.releaseResources();
}

void DeckLoop::setFile (const juce::File& f)
{
    juce::AudioBuffer<float> old, oldVoz, oldInstr;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        armed = wrapping = exiting = closePending = false;
        memLength = memPos = 0;
        startSample = endSample = 0;
        pendingLength = pendingPos = 0;
        std::swap (old, memory);
        std::swap (oldVoz, memVoz);
        std::swap (oldInstr, memInstr);
        memStems = false;
        publish();
    }

    // Nao espera nem para o Warmer (antes: stopThread (4000) aqui travava o LOAD e podia matar a thread).
    std::unique_ptr<juce::AudioFormatReader> velho;
    {
        const juce::ScopedLock rl (readerLock);
        velho = std::move (loopReader);
        file = f;
    }

    {
        const juce::ScopedLock pl (pedidoLock);
        pedido = f;
        ++pedidoGeracao;
    }

    if (! warmer.isThreadRunning())
        warmer.startThread (juce::Thread::Priority::low);

    warmer.notify();
}

bool DeckLoop::fillMemory (double start, double end, juce::AudioBuffer<float>& dest,
                           juce::AudioBuffer<float>* destVoz, juce::AudioBuffer<float>* destInstr)
{
    const juce::ScopedLock rl (readerLock);

    if (loopReader == nullptr)
        loopReader.reset (formats.createReaderFor (file));

    auto* reader = loopReader.get();

    if (reader == nullptr || end <= start)
        return false;

    // Le o trecho pelo mesmo caminho que o leitor da faixa usa (o mesmo conversor de taxa),
    // para o som da memoria ser identico ao da faixa: a volta do loop fica sem emenda.
    const double ratio = reader->sampleRate / rate;          // amostras do arquivo por amostra da placa

    // A memoria tem que soar igual ao que o leitor da faixa toca em cada posicao que ele informa
    // (ele informa umas amostras a frente do som): sem isso, a saida do loop repetia 2 ou 3 amostras.
    const auto startDev = juce::jmax ((juce::int64) 0, (juce::int64) std::round (start * rate) - transportLag (reader->sampleRate, rate));

    // Um pouco antes do inicio, para o conversor "esquentar".
    const auto prerollStart = juce::jmax ((juce::int64) 0, startDev - 512);
    const int preroll = (int) (startDev - prerollStart);
    const int outLength = (int) std::ceil ((end - start) * rate);

    // Uma copia, para nao segurar a chave dos stems durante a leitura.
    Envolver envolverAgora;
    {
        const juce::SpinLock::ScopedLockType el (envolverLock);
        envolverAgora = envolver;
    }

    // saida 0 = a faixa original; 1 = so a voz; 2 = so o instrumental.
    auto le = [&] (int saida, juce::AudioBuffer<float>& destino) -> bool
    {
        juce::AudioFormatReaderSource source (reader, false);      // o leitor continua guardado
        std::unique_ptr<juce::PositionableAudioSource> envolto;

        if (saida != 0)
        {
            envolto = envolverAgora ? envolverAgora (source, saida) : nullptr;

            if (envolto == nullptr)
                return false;
        }

        juce::PositionableAudioSource& fonte = envolto != nullptr ? *envolto : static_cast<juce::PositionableAudioSource&> (source);
        juce::ResamplingAudioSource resampler (&fonte, false, 2);
        resampler.setResamplingRatio (ratio);

        constexpr int block = 4096;
        resampler.prepareToPlay (block, rate);
        source.setNextReadPosition ((juce::int64) std::round ((double) prerollStart * ratio));

        const int total = preroll + outLength;
        juce::AudioBuffer<float> all (2, total);
        juce::AudioBuffer<float> chunk (2, block);

        for (int done = 0; done < total;)
        {
            const int n = juce::jmin (block, total - done);
            chunk.clear();
            juce::AudioSourceChannelInfo info (&chunk, 0, n);
            resampler.getNextAudioBlock (info);

            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, done, chunk, ch, 0, n);

            done += n;
        }

        resampler.releaseResources();
        destino.setSize (2, outLength, false, false, true);

        for (int ch = 0; ch < 2; ++ch)
            destino.copyFrom (ch, 0, all, ch, preroll, outLength);

        return true;
    };

    if (! le (0, dest))
        return false;

    // Os stems do trecho, se ja estao prontos na memoria (sem eles, o loop toca a original).
    const auto est = std::atomic_load (&estadoStems);
    const bool comStems = destVoz != nullptr && destInstr != nullptr && est != nullptr && est->agora() != nullptr
                          && le (1, *destVoz) && le (2, *destInstr);

    if (! comStems)
    {
        if (destVoz != nullptr)     destVoz->setSize (0, 0);
        if (destInstr != nullptr)   destInstr->setSize (0, 0);
    }

    return true;
}

void DeckLoop::copiaDaMemoria (juce::AudioBuffer<float>& out, int offset, int pos, int count)
{
    const int canais = juce::jmin (2, out.getNumChannels());
    const auto est = memStems ? std::atomic_load (&estadoStems) : nullptr;
    const auto* d = est != nullptr ? est->agora() : nullptr;

    if (d == nullptr || ! Stems::modoStems().load()
        || memVoz.getNumSamples() < pos + count || memInstr.getNumSamples() < pos + count)
    {
        for (int ch = 0; ch < canais; ++ch)
            out.copyFrom (ch, offset, memory, ch, pos, count);

        gVozAntes = gInstrAntes = 1.0f;
        return;
    }

    // A mistura com o knob deste momento (a mesma conta da faixa fora do loop), sem degrau.
    const float gV = Stems::ganhoDoEq (est->alto.load()), gI = Stems::ganhoDoEq (est->baixo.load());
    const float eT = Stems::extrairTirar().load(), eI = Stems::extrairIsolar().load();

    for (int ch = 0; ch < canais; ++ch)
    {
        const float* o = memory.getReadPointer (ch, pos);
        const float* v = memVoz.getReadPointer (ch, pos);
        const float* i = memInstr.getReadPointer (ch, pos);
        float* s = out.getWritePointer (ch, offset);

        for (int k = 0; k < count; ++k)
        {
            const float t = count > 1 ? (float) k / (float) (count - 1) : 1.0f;
            s[k] = Stems::mistura (o[k], v[k], i[k], gVozAntes + (gV - gVozAntes) * t,
                                   gInstrAntes + (gI - gInstrAntes) * t, eT, eI);
        }
    }

    gVozAntes = gV;
    gInstrAntes = gI;
}

bool DeckLoop::activate (double start, double end, bool closeAtCurrentPosition, bool jumpNow, double minimo)
{
    const double trackLength = transport.getLengthInSeconds();
    start = juce::jlimit (0.0, juce::jmax (0.0, trackLength), start);
    end = juce::jlimit (start, juce::jmax (start, trackLength), end);

    if (! closeAtCurrentPosition && end - start < minimo)
        return false;

    // LOOP OUT: o fim exato so e conhecido no proximo bloco de audio, entao le um pouco a mais.
    const double readEnd = closeAtCurrentPosition ? juce::jmin (trackLength, juce::jmax (end, start) + 1.0) : end;

    juce::AudioBuffer<float> fresh, freshVoz, freshInstr;

    if (! fillMemory (start, readEnd, fresh, &freshVoz, &freshInstr))
        return false;

    double jumpTo = -1.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (memory, fresh);
        std::swap (memVoz, freshVoz);
        std::swap (memInstr, freshInstr);
        memStems = memVoz.getNumSamples() > 0;
        startSample = (juce::int64) std::round (start * rate);
        memLength = closeAtCurrentPosition ? memory.getNumSamples()
                                           : juce::jmin (memory.getNumSamples(), (int) std::round ((end - start) * rate));
        endSample = startSample + memLength;
        armed = true;
        exiting = false;
        pendingLength = pendingPos = 0;
        closePending = closeAtCurrentPosition;
        memPos = 0;
        wrapping = jumpNow;

        if (jumpNow)
            jumpTo = (double) endSample / rate;

        // A faixa ja passou do fim enquanto o trecho era lido (ou o DJ apertou depois da batida):
        // comeca a repetir agora, no ponto do loop em que a musica estaria. Sem isso, o loop
        // ficava esperando um fim que ja tinha passado e nunca voltava.
        const auto readPos = transport.getNextReadPosition();

        if (! jumpNow && ! closeAtCurrentPosition && memLength > 0 && readPos >= endSample)
        {
            wrapping = true;
            memPos = (int) ((readPos - startSample) % memLength);
            jumpTo = (double) endSample / rate;
        }

        publish();
    }

    // O leitor da faixa ja vai esperar no fim do loop, para a saida sem emenda.
    if (jumpTo >= 0.0)
        seekTransportTo (jumpTo);

    return true;
}

bool DeckLoop::reloop()
{
    double jumpTo = 0.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || file == juce::File())
            return false;

        armed = wrapping = true;
        exiting = closePending = false;
        memPos = 0;
        pendingLength = pendingPos = 0;
        jumpTo = (double) endSample / rate;
        publish();
    }

    seekTransportTo (jumpTo);
    return true;
}

void DeckLoop::exit()
{
    const juce::SpinLock::ScopedLockType sl (lock);

    if (wrapping)
        exiting = true;          // termina o trecho e segue a musica
    else
        armed = false;

    closePending = false;
    publish();
}

void DeckLoop::cancel()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    armed = wrapping = exiting = closePending = catchUp = false;
    pendingLength = pendingPos = 0;
    publish();
}

bool DeckLoop::resize (double factor)
{
    double oldStart = 0.0, oldLength = 0.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || closePending)
            return false;

        oldStart = (double) startSample / rate;
        oldLength = (double) memLength / rate;
    }

    const double newLength = juce::jlimit (minSeconds, maxSeconds, oldLength * factor);
    const double trackLength = transport.getLengthInSeconds();

    if (oldStart + newLength > trackLength || std::abs (newLength - oldLength) < 1.0e-6)
        return false;

    juce::AudioBuffer<float> fresh, freshVoz, freshInstr;

    if (factor > 1.0 && ! fillMemory (oldStart, oldStart + newLength, fresh, &freshVoz, &freshInstr))
        return false;

    const double transportPos = transport.getCurrentPosition();
    double jumpTo = -1.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (factor > 1.0)
        {
            std::swap (memory, fresh);
            std::swap (memVoz, freshVoz);
            std::swap (memInstr, freshInstr);
            memStems = memVoz.getNumSamples() > 0;
        }

        memLength = juce::jmin (memory.getNumSamples(), (int) std::round (newLength * rate));
        endSample = startSample + memLength;

        if (wrapping)
        {
            memPos %= juce::jmax (1, memLength);
            pendingLength = pendingPos = 0;
            jumpTo = (double) endSample / rate;
        }
        else if (armed && transportPos * rate >= (double) endSample)
        {
            // A faixa ja passou do novo fim: comeca a repetir agora.
            wrapping = true;
            memPos = (int) (((juce::int64) (transportPos * rate) - startSample) % juce::jmax (1, memLength));
            pendingLength = pendingPos = 0;
            jumpTo = (double) endSample / rate;
        }

        publish();
    }

    if (jumpTo >= 0.0)
        seekTransportTo (jumpTo);

    return true;
}

bool DeckLoop::shift (double seconds)
{
    double oldStart = 0.0, length = 0.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || closePending || ! armed || exiting)
            return false;

        oldStart = (double) startSample / rate;
        length = (double) memLength / rate;
    }

    const double newStart = oldStart + seconds;

    if (newStart < 0.0 || newStart + length > transport.getLengthInSeconds())
        return false;

    juce::AudioBuffer<float> fresh, freshVoz, freshInstr;

    if (! fillMemory (newStart, newStart + length, fresh, &freshVoz, &freshInstr))
        return false;

    double jumpTo = -1.0, moveTransportTo = -1.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || ! armed || exiting)
            return false;

        std::swap (memory, fresh);
        std::swap (memVoz, freshVoz);
        std::swap (memInstr, freshInstr);
        memStems = memVoz.getNumSamples() > 0;
        memLength = juce::jmin (memory.getNumSamples(), memLength);
        const auto delta = (juce::int64) std::round (seconds * rate);
        startSample += delta;
        endSample = startSample + memLength;

        if (wrapping)
        {
            // Repetindo da memoria: segue no mesmo ponto do loop; a faixa espera no fim novo (saida sem emenda).
            memPos %= juce::jmax (1, memLength);
            pendingLength = pendingPos = 0;
            jumpTo = (double) endSample / rate;
        }
        else
        {
            // Ainda tocando a faixa ate o fim do loop pela primeira vez: a faixa anda junto.
            moveTransportTo = transport.getCurrentPosition() + seconds;
        }

        publish();
    }

    if (jumpTo >= 0.0)
        seekTransportTo (jumpTo);
    else if (moveTransportTo >= 0.0)
        transport.setPosition (moveTransportTo);

    return true;
}

bool DeckLoop::ajusta (double newStart, double newEnd)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || closePending || ! armed || exiting)
            return false;
    }

    if (newStart < 0.0 || newEnd > transport.getLengthInSeconds() || newEnd - newStart < minSeconds
        || newEnd - newStart > maxSeconds)
        return false;

    juce::AudioBuffer<float> fresh, freshVoz, freshInstr;

    if (! fillMemory (newStart, newEnd, fresh, &freshVoz, &freshInstr))
        return false;

    const double transportPos = transport.getCurrentPosition();
    double jumpTo = -1.0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        if (memLength <= 0 || ! armed || exiting)
            return false;

        const auto ouvido = startSample + memPos;      // repetindo: a amostra que esta saindo agora
        std::swap (memory, fresh);
        std::swap (memVoz, freshVoz);
        std::swap (memInstr, freshInstr);
        memStems = memVoz.getNumSamples() > 0;
        startSample = (juce::int64) std::round (newStart * rate);
        memLength = juce::jmax (1, juce::jmin (memory.getNumSamples(), (int) std::round ((newEnd - newStart) * rate)));
        endSample = startSample + memLength;

        if (wrapping)
        {
            memPos = (int) (((ouvido - startSample) % memLength + memLength) % memLength);
            pendingLength = pendingPos = 0;
            jumpTo = (double) endSample / rate;
        }
        else if (transportPos * rate >= (double) endSample || transportPos * rate < (double) startSample)
        {
            // A faixa ficou fora do loop novo: comeca a repetir agora, do inicio.
            wrapping = true;
            memPos = 0;
            pendingLength = pendingPos = 0;
            jumpTo = (double) endSample / rate;
        }

        publish();
    }

    if (jumpTo >= 0.0)
        seekTransportTo (jumpTo);

    return true;
}

void DeckLoop::seekTransportTo (double endSeconds)
{
    transport.setPosition (juce::jmax (0.0, endSeconds - 0.1));

    const juce::SpinLock::ScopedLockType sl (lock);
    catchUp = true;
}

void DeckLoop::runCatchUp()
{
    // Chamado no audio, enquanto o som sai da memoria.
    for (int tries = 0; catchUp && tries < 8; ++tries)
    {
        const auto need = endSample - transport.getNextReadPosition();

        if (need <= 0)
        {
            catchUp = false;
            break;
        }

        juce::AudioSourceChannelInfo info (&scratch, 0, (int) juce::jmin ((juce::int64) scratch.getNumSamples(), need));
        transport.getNextAudioBlock (info);
    }
}

// A tela so le estes valores, publicados pelo audio: ela nunca segura o audio esperando.
bool DeckLoop::isActive() const     { return pubActive.load(); }
bool DeckLoop::isRepeating() const  { return pubRepeating.load(); }
bool DeckLoop::hasLoop() const      { return pubHasLoop.load(); }
double DeckLoop::loopStart() const  { return pubStart.load(); }
double DeckLoop::loopEnd() const    { return pubEnd.load(); }

double DeckLoop::currentPosition (double transportSeconds) const
{
    if (pubRepeating.load())
        return pubPosition.load();

    return transportSeconds - pubPendingSeconds.load();
}

void DeckLoop::publish()
{
    // Chamado com a trava segura (no audio ou num comando).
    pubActive.store (armed && ! exiting);
    pubRepeating.store (wrapping);
    pubHasLoop.store (memLength > 0 && ! closePending);
    pubStart.store ((double) startSample / rate);
    pubEnd.store ((double) endSample / rate);
    pubPosition.store ((double) (startSample + memPos) / rate);
    pubPendingSeconds.store (pendingPos < pendingLength ? (double) (pendingLength - pendingPos) / rate : 0.0);
}

void DeckLoop::readMemory (juce::AudioBuffer<float>& out, int offset, int count)
{
    // Copia do trecho guardado, voltando ao inicio quando chega no fim.
    while (count > 0 && wrapping)
    {
        const int chunk = juce::jmin (count, memLength - memPos);

        copiaDaMemoria (out, offset, memPos, chunk);

        memPos += chunk;
        offset += chunk;
        count -= chunk;

        if (memPos >= memLength)
        {
            memPos = 0;

            if (exiting)
            {
                wrapping = exiting = armed = false;
                break;
            }
        }
    }
}

void DeckLoop::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    // O audio nunca espera: se um comando da tela estiver mexendo no loop neste instante
    // (coisa de microssegundos, so ao apertar um botao), este bloco segue sem o loop.
    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked())
    {
        if (pubRepeating.load())
        {
            // Parado: o leitor recebe o pedido mesmo assim, para confirmar a parada (veja abaixo).
            if (! transport.isPlaying())
                transport.getNextAudioBlock (info);

            info.clearActiveBufferRegion();
        }
        else
            transport.getNextAudioBlock (info);

        return;
    }

    processBlock (info);
    publish();
}

void DeckLoop::processBlock (const juce::AudioSourceChannelInfo& info)
{
    auto& buffer = *info.buffer;
    const bool playing = transport.isPlaying();
    int offset = info.startSample;
    int remaining = info.numSamples;

    // LOOP OUT: o fim do loop e onde a faixa esta agora.
    if (closePending)
    {
        closePending = false;
        const auto now = transport.getNextReadPosition();
        memLength = (int) juce::jlimit ((juce::int64) 0, (juce::int64) memory.getNumSamples(), now - startSample);

        if (memLength < (int) (minSeconds * rate))
        {
            armed = false;
            memLength = 0;
        }
        else
        {
            endSample = startSample + memLength;
            wrapping = true;
            memPos = 0;
            pendingLength = pendingPos = 0;
        }
    }

    // 1. Repetindo: o som sai da memoria.
    if (wrapping)
    {
        if (memLength <= 0)
        {
            wrapping = exiting = armed = false;
        }
        else if (! playing)
        {
            // Com o loop repetindo, o som sai da memoria e o leitor nao recebe pedido nenhum. O
            // AudioTransportSource::stop() do JUCE espera o audio pedir um bloco para confirmar a
            // parada (ate 500 x 2 ms): a janela parava ~1,3 s em cada Q, W ou Ctrl+Q com um loop
            // ou o Loop Out ligado (lentidao.txt de 02/12, 10:23; o mesmo da Freada na beta5).
            // Parado, o leitor so confirma e devolve silencio, sem andar na faixa.
            transport.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, offset, remaining));

            // Pausa no meio do loop: termina o bloco abaixando o volume, sem estalo.
            buffer.clear (offset, remaining);

            if (wasPlaying)
            {
                const int chunk = juce::jmin (remaining, memLength - memPos);

                copiaDaMemoria (buffer, offset, memPos, chunk);

                buffer.applyGainRamp (offset, chunk, 1.0f, 0.0f);
            }

            wasPlaying = false;
            return;
        }
    }

    if (wrapping)
    {
        const int before = remaining;
        const int startOffset = offset;
        const bool resumed = ! wasPlaying;

        while (remaining > 0 && wrapping)
        {
            const int chunk = juce::jmin (remaining, memLength - memPos);
            readMemory (buffer, offset, chunk);
            offset += chunk;
            remaining -= chunk;
        }

        if (resumed)
            buffer.applyGainRamp (startOffset, before - remaining, 0.0f, 1.0f);

        if (catchUp)
            runCatchUp();
    }

    wasPlaying = playing;

    // 2. Saindo do loop: o pedacinho da faixa que tinha passado do fim.
    if (remaining > 0 && pendingPos < pendingLength)
    {
        const int chunk = juce::jmin (remaining, pendingLength - pendingPos);

        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
            buffer.copyFrom (ch, offset, pending, ch, pendingPos, chunk);

        pendingPos += chunk;
        offset += chunk;
        remaining -= chunk;
    }

    // 3. A faixa, normalmente.
    if (remaining <= 0)
        return;

    const auto p0 = transport.getNextReadPosition();
    juce::AudioSourceChannelInfo sub (&buffer, offset, remaining);
    transport.getNextAudioBlock (sub);

    // Chegou no fim do loop dentro deste bloco: o resto ja sai do inicio do loop.
    if (armed && playing && memLength > 0 && p0 < endSample && p0 + remaining > endSample)
    {
        const int k = (int) (endSample - p0);
        const int overshoot = remaining - k;

        if (pending.getNumSamples() < overshoot)
            pending.setSize (2, overshoot, false, false, true);

        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
            pending.copyFrom (ch, 0, buffer, ch, offset + k, overshoot);

        pendingLength = overshoot;
        pendingPos = 0;

        wrapping = true;
        memPos = 0;
        offset += k;
        remaining = overshoot;

        while (remaining > 0 && wrapping)
        {
            const int chunk = juce::jmin (remaining, memLength - memPos);
            readMemory (buffer, offset, chunk);
            offset += chunk;
            remaining -= chunk;
        }
    }
}
}
