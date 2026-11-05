#include "NvdaVoice.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace cafdj
{
NvdaVoice::NvdaVoice()
    : juce::Thread ("CAF-DJ voz do NVDA no fone")
{
   #if JUCE_WINDOWS
    stopEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
   #endif
}

NvdaVoice::~NvdaVoice()
{
    setEnabled (false);

   #if JUCE_WINDOWS
    if (stopEvent != nullptr)
        CloseHandle ((HANDLE) stopEvent);
   #endif
}

void NvdaVoice::setEnabled (bool on)
{
    if (enabled.exchange (on) == on)
        return;

    if (on)
    {
       #if JUCE_WINDOWS
        ResetEvent ((HANDLE) stopEvent);
       #endif
        startThread (juce::Thread::Priority::high);
        return;
    }

    // Desligar: o canal fecha, e o complemento devolve a voz ao computador.
    signalThreadShouldExit();
   #if JUCE_WINDOWS
    SetEvent ((HANDLE) stopEvent);
   #endif
    stopThread (3000);
    connected.store (false);

    for (auto& s : streams)
    {
        s.flushTo.store (s.written);
        s.player = 0;
    }
}

juce::File NvdaVoice::addonFile()
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getSiblingFile ("CAF-DJ-fone.nvda-addon");
}

bool NvdaVoice::addonInstalled()
{
    const auto addons = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                            .getChildFile ("nvda").getChildFile ("addons");

    return addons.getChildFile ("cafdjFone").getChildFile ("manifest.ini").existsAsFile()
        || addons.getChildFile ("cafdjFone.pendingInstall").getChildFile ("manifest.ini").existsAsFile();
}

void NvdaVoice::prepare (double rate)
{
    deviceRate.store (rate > 0.0 ? rate : 44100.0);
}

NvdaVoice::Stream& NvdaVoice::streamFor (juce::uint32 player)
{
    const auto now = juce::Time::getMillisecondCounter();
    Stream* oldest = &streams[0];

    for (auto& s : streams)
    {
        if (s.player == player)
        {
            s.lastUsedMs = now;
            return s;
        }

        if (s.player == 0 || s.lastUsedMs < oldest->lastUsedMs)
            oldest = &s;
    }

    // Tocador novo (voz, bipe, som do NVDA): ocupa o lugar livre ou o mais antigo.
    oldest->player = player;
    oldest->lastUsedMs = now;
    oldest->rate = 0;
    oldest->pendingL.clear();
    oldest->pendingR.clear();
    oldest->trimming = true;
    oldest->flushTo.store (oldest->written);
    return *oldest;
}

void NvdaVoice::receive (juce::uint32 player, const void* pcm, int bytes, int rate, int channels, int bits)
{
    if (bytes <= 0 || rate <= 0 || channels <= 0 || (bits != 8 && bits != 16 && bits != 24 && bits != 32))
        return;

    auto& s = streamFor (player);

    if (s.rate != rate)
    {
        s.rate = rate;
        s.interpL.reset();
        s.interpR.reset();
        s.pendingL.clear();
        s.pendingR.clear();
    }

    // PCM inteiro -> float (estereo: mono vai para os dois lados).
    const int bytesPer = bits / 8;
    const int frames = bytes / (bytesPer * channels);
    const auto* p = static_cast<const juce::uint8*> (pcm);

    auto sample = [&] (int frame, int ch) -> float
    {
        const auto* q = p + ((size_t) frame * (size_t) channels + (size_t) ch) * (size_t) bytesPer;

        switch (bits)
        {
            case 8:  return ((float) q[0] - 128.0f) / 128.0f;
            case 16: return (float) (juce::int16) (q[0] | (q[1] << 8)) / 32768.0f;
            case 24: return (float) ((juce::int32) ((juce::uint32) q[0] << 8 | (juce::uint32) q[1] << 16 | (juce::uint32) q[2] << 24) >> 8) / 8388608.0f;
            default: return (float) (juce::int32) ((juce::uint32) q[0] | (juce::uint32) q[1] << 8 | (juce::uint32) q[2] << 16 | (juce::uint32) q[3] << 24) / 2147483648.0f;
        }
    };

    for (int f = 0; f < frames; ++f)
    {
        const float l = sample (f, 0), r = sample (f, juce::jmin (1, channels - 1));

        // Como o NVDA faz: o silencio do comeco de cada fala nao toca (a voz responde mais rapido).
        if (s.trimming)
        {
            if (std::abs (l) < 1.0f / 1024.0f && std::abs (r) < 1.0f / 1024.0f)
                continue;

            s.trimming = false;
        }

        s.pendingL.push_back (l);
        s.pendingR.push_back (r);
    }

    // Na taxa da placa (o NVDA fala a 16 ou 22 kHz; a placa roda a 44,1 ou 48 kHz).
    const double ratio = (double) rate / deviceRate.load();
    const int available = (int) s.pendingL.size();
    const int produce = (int) ((double) (available - 4) / ratio);

    if (produce <= 0)
        return;

    tmpL.resize ((size_t) produce);
    tmpR.resize ((size_t) produce);
    const int usedL = s.interpL.process (ratio, s.pendingL.data(), tmpL.data(), produce);
    s.interpR.process (ratio, s.pendingR.data(), tmpR.data(), produce);
    s.pendingL.erase (s.pendingL.begin(), s.pendingL.begin() + juce::jmin (usedL, available));
    s.pendingR.erase (s.pendingR.begin(), s.pendingR.begin() + juce::jmin (usedL, available));

    // Para o audio. Cheio (o audio parou?): o que nao cabe fica de fora.
    int start1, size1, start2, size2;
    s.fifo.prepareToWrite (produce, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) { s.bufL[(size_t) (start1 + i)] = tmpL[(size_t) i]; s.bufR[(size_t) (start1 + i)] = tmpR[(size_t) i]; }
    for (int i = 0; i < size2; ++i) { s.bufL[(size_t) (start2 + i)] = tmpL[(size_t) (size1 + i)]; s.bufR[(size_t) (start2 + i)] = tmpR[(size_t) (size1 + i)]; }

    s.fifo.finishedWrite (size1 + size2);
    s.written += size1 + size2;
}

void NvdaVoice::stopPlayer (juce::uint32 player)
{
    for (auto& s : streams)
    {
        if (s.player == player)
        {
            s.pendingL.clear();
            s.pendingR.clear();
            s.interpL.reset();
            s.interpR.reset();
            s.trimming = true;
            s.flushTo.store (s.written);    // o audio joga fora o que chegou ate aqui e ainda nao tocou
        }
    }
}

void NvdaVoice::endOfSpeech (juce::uint32 player)
{
    for (auto& s : streams)
        if (s.player == player)
            s.trimming = true;
}

void NvdaVoice::mixInto (juce::AudioBuffer<float>& out, int left, int right, int start, int n, float gain)
{
    lastMixMs.store (juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter()));     // o audio esta rodando

    for (auto& s : streams)
    {
        // O NVDA calou (ou o tocador mudou): o que chegou antes disso nao toca mais.
        // So o que chegou antes: a fala nova, que pode ja estar na fila, fica.
        if (const auto skip = s.flushTo.load() - s.readCount; skip > 0)
        {
            const int drop = (int) juce::jmin ((juce::int64) s.fifo.getNumReady(), skip);
            int a1, b1, a2, b2;
            s.fifo.prepareToRead (drop, a1, b1, a2, b2);
            s.fifo.finishedRead (b1 + b2);
            s.readCount += b1 + b2;
        }

        const int take = juce::jmin (n, s.fifo.getNumReady());

        if (take <= 0)
            continue;

        int start1, size1, start2, size2;
        s.fifo.prepareToRead (take, start1, size1, start2, size2);
        auto* l = out.getWritePointer (left, start);
        auto* r = out.getWritePointer (right, start);

        for (int i = 0; i < size1; ++i) { l[i] += gain * s.bufL[(size_t) (start1 + i)]; r[i] += gain * s.bufR[(size_t) (start1 + i)]; }
        for (int i = 0; i < size2; ++i) { l[size1 + i] += gain * s.bufL[(size_t) (start2 + i)]; r[size1 + i] += gain * s.bufR[(size_t) (start2 + i)]; }

        s.fifo.finishedRead (size1 + size2);
        s.readCount += size1 + size2;
    }
}

void NvdaVoice::consume (std::vector<juce::uint8>& data)
{
    // Mensagens completas.
    size_t pos = 0;

    while (data.size() - pos >= 20)
    {
        const auto* h = data.data() + pos;
        auto u32 = [h] (int o) { return (juce::uint32) h[o] | (juce::uint32) h[o + 1] << 8 | (juce::uint32) h[o + 2] << 16 | (juce::uint32) h[o + 3] << 24; };
        auto u16 = [h] (int o) { return (int) (h[o] | h[o + 1] << 8); };

        if (h[0] != 'C' || h[1] != 'D' || h[2] != 'J')
        {
            data.clear();       // fora de sincronia: descarta e espera a proxima
            pos = 0;
            break;
        }

        const juce::uint32 length = u32 (16);

        if (length > (1u << 22))
        {
            data.clear();       // tamanho impossivel: descarta
            return;
        }

        if (data.size() - pos < 20 + (size_t) length)
            break;

        if (h[3] == 'A')
            receive (u32 (4), h + 20, (int) length, (int) u32 (8), u16 (12), u16 (14));
        else if (h[3] == 'S')
            stopPlayer (u32 (4));
        else if (h[3] == 'I')
            endOfSpeech (u32 (4));

        pos += 20 + (size_t) length;
    }

    data.erase (data.begin(), data.begin() + (std::ptrdiff_t) pos);
}

bool NvdaVoice::audioRunning() const
{
    const auto last = lastMixMs.load();
    return last != 0 && juce::Time::getMillisecondCounter() - last < 500;
}

void NvdaVoice::run()
{
   #if JUCE_WINDOWS
    // Um cliente por vez (o NVDA). Nada espera para sempre: o evento de parar acorda tudo, e a cada
    // quarto de segundo confere se o audio esta rodando. Placa parada (controladora desligada, placa
    // trocando): o canal fecha e o NVDA volta a falar no computador ate o audio voltar.
    auto finish = [] (HANDLE pipe, OVERLAPPED& ov)
    {
        DWORD ignored = 0;
        CancelIo (pipe);
        GetOverlappedResult (pipe, &ov, &ignored, TRUE);    // a leitura cancelada terminou de vez
    };

    while (! threadShouldExit())
    {
        if (! audioRunning())
        {
            wait (250);
            continue;
        }

        HANDLE pipe = CreateNamedPipeW (L"\\\\.\\pipe\\CAF-DJ-voz", PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
                                        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 0, 1 << 17, 0, nullptr);

        if (pipe == INVALID_HANDLE_VALUE)
        {
            wait (1000);
            continue;
        }

        OVERLAPPED ov {};
        ov.hEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        HANDLE waits[2] = { ov.hEvent, (HANDLE) stopEvent };

        // Espera o NVDA ligar. Retorna true quando a operacao terminou; false = desistir.
        auto waitFor = [&]() -> bool
        {
            for (;;)
            {
                const DWORD w = WaitForMultipleObjects (2, waits, FALSE, 250);

                if (w == WAIT_OBJECT_0)
                    return true;

                if (w != WAIT_TIMEOUT || threadShouldExit() || ! audioRunning())
                {
                    finish (pipe, ov);
                    return false;
                }
            }
        };

        bool ok = ConnectNamedPipe (pipe, &ov) != 0;
        const DWORD err = ok ? 0 : GetLastError();

        if (! ok && err == ERROR_IO_PENDING)
            ok = waitFor();
        else if (! ok && err == ERROR_PIPE_CONNECTED)
            ok = true;

        if (ok)
        {
            connected.store (true);
            std::vector<juce::uint8> data;
            std::vector<juce::uint8> chunk (16384);

            while (! threadShouldExit())
            {
                ResetEvent (ov.hEvent);
                DWORD got = 0;
                bool read = ReadFile (pipe, chunk.data(), (DWORD) chunk.size(), &got, &ov) != 0;

                if (! read && GetLastError() == ERROR_IO_PENDING)
                {
                    if (! waitFor())
                        break;

                    read = GetOverlappedResult (pipe, &ov, &got, FALSE) != 0;
                }

                if (! read || got == 0)
                    break;      // o NVDA fechou (ou reiniciou): espera de novo

                data.insert (data.end(), chunk.begin(), chunk.begin() + (std::ptrdiff_t) got);
                consume (data);
            }

            connected.store (false);
        }

        CloseHandle (ov.hEvent);
        DisconnectNamedPipe (pipe);
        CloseHandle (pipe);
    }
   #endif
}
}
