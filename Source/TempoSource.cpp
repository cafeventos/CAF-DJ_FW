#include "TempoSource.h"
#include "SoundTouch.h"

namespace cafdj
{
namespace
{
    constexpr int pullFrames = 512;        // quanto o SoundTouch recebe de cada vez
}

TempoSource::TempoSource (juce::AudioSource* in)
    : input (in), resampler (in, false, 2), st (std::make_unique<soundtouch::SoundTouch>())
{
    st->setChannels (2);
    st->setSetting (SETTING_USE_QUICKSEEK, 0);      // busca completa: melhor som (o computador aguenta)
}

TempoSource::~TempoSource() = default;

void TempoSource::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    resampler.prepareToPlay (samplesPerBlockExpected, rate);
    st->setSampleRate ((unsigned int) juce::roundToInt (rate));
    st->clear();
    appliedTempo = appliedPitch = -1.0;
    inBuffer.setSize (2, pullFrames);
    interleavedIn.assign ((size_t) pullFrames * 2, 0.0f);
    interleavedOut.assign ((size_t) juce::jmax (samplesPerBlockExpected, 512) * 4, 0.0f);
}

void TempoSource::releaseResources()
{
    resampler.releaseResources();
}

void TempoSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    const bool stretching = isStretching();

    if (! stretching)
    {
        if (wasStretching)
        {
            st->clear();        // ao voltar a ligar, comeca limpo
            wasStretching = false;
            latency.store (0.0);
        }

        resampler.setResamplingRatio (ratio_.load());
        resampler.getNextAudioBlock (info);
        return;
    }

    if (! wasStretching)
    {
        // O reamostrador guarda um pouquinho de som: nao importa, o SoundTouch comeca do ponto atual.
        st->clear();
        wasStretching = true;
    }

    stretchBlock (info);
}

void TempoSource::stretchBlock (const juce::AudioSourceChannelInfo& info)
{
    if (flushRequested.exchange (false))
        st->clear();

    // Com trava: so a velocidade muda (o tom fica). Sem trava, mas com o tom mudado: a velocidade
    // muda o tom tambem (como um toca-discos), mais os semitons escolhidos.
    const double tempo = juce::jlimit (0.25, 4.0, ratio_.load());
    const double shift = std::pow (2.0, semitones_.load() / 12.0);
    const double pitch = keyLock_.load() ? shift : shift * tempo;

    if (tempo != appliedTempo)  { st->setTempo (tempo); appliedTempo = tempo; }
    if (pitch != appliedPitch)  { st->setPitch (pitch); appliedPitch = pitch; }

    const int n = info.numSamples;

    if ((int) interleavedOut.size() < n * 2)
        interleavedOut.resize ((size_t) n * 2);

    // Alimenta ate ter som suficiente para o bloco (com um limite, para nunca girar sem fim).
    for (int guard = 0; (int) st->numSamples() < n && guard < 64; ++guard)
    {
        juce::AudioSourceChannelInfo in (&inBuffer, 0, pullFrames);
        inBuffer.clear();
        input->getNextAudioBlock (in);

        for (int i = 0; i < pullFrames; ++i)
        {
            interleavedIn[(size_t) i * 2]     = inBuffer.getSample (0, i);
            interleavedIn[(size_t) i * 2 + 1] = inBuffer.getSample (1, i);
        }

        st->putSamples (interleavedIn.data(), (unsigned int) pullFrames);
    }

    const auto got = (int) st->receiveSamples (interleavedOut.data(), (unsigned int) n);

    for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
    {
        auto* out = info.buffer->getWritePointer (ch, info.startSample);
        const int c = juce::jmin (ch, 1);

        for (int i = 0; i < got; ++i)
            out[i] = interleavedOut[(size_t) i * 2 + (size_t) c];

        for (int i = got; i < n; ++i)
            out[i] = 0.0f;
    }

    // O que ainda esta la dentro, em segundos da faixa: o que entrou e nao foi processado, mais o que
    // ja saiu processado e espera (contado na velocidade da faixa).
    const double waitingIn = (double) st->numUnprocessedSamples();
    const double waitingOut = (double) st->numSamples() * tempo;
    latency.store ((waitingIn + waitingOut) / rate);
}
}
