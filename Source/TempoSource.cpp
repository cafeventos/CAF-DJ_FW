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

double TempoSource::advanceBrake (int n, float& gainFrom, float& gainTo)
{
    if (brakeCancel.exchange (false))
    {
        brakeMul = 1.0;
        lastBrakeGain = 1.0f;
        discardBlock = true;
    }

    if (brakeRequested.exchange (false))
    {
        brakeMul = 1.0;
        lastBrakeGain = 1.0f;
        discardBlock = false;
        brakeDone.store (false);
        braking.store (true);
    }

    gainFrom = gainTo = 1.0f;

    if (! braking.load())
        return 1.0;

    // A velocidade cai em linha reta; no ultimo terco o som tambem some (ninguem ouve o vinil a 2 rpm).
    brakeMul = juce::jmax (0.0, brakeMul - (double) n / (brakeSeconds.load() * rate));
    gainFrom = lastBrakeGain;
    gainTo = (float) juce::jlimit (0.0, 1.0, brakeMul / 0.33);
    lastBrakeGain = gainTo;

    if (brakeMul <= 0.02)
        brakeDone.store (true);

    return juce::jmax (0.02, brakeMul);
}

void TempoSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    float gainFrom = 1.0f, gainTo = 1.0f;
    const double brake = advanceBrake (info.numSamples, gainFrom, gainTo);

    if (brakeDone.load())
    {
        info.clearActiveBufferRegion();     // a freada acabou: silencio ate o deck parar
        return;
    }

    if (discardBlock)
    {
        // Logo depois da freada (ou de parar no meio dela): o deck acabou de parar e o transporte
        // ainda entrega um ultimo bloco, em velocidade normal, sumindo. Era o "artefato" no fim da
        // freada. Esse bloco e o resto do som lento guardado no reamostrador e no SoundTouch vao fora.
        discardBlock = false;
        input->getNextAudioBlock (info);
        info.clearActiveBufferRegion();
        resampler.flushBuffers();
        st->clear();
        return;
    }

    if (brake < 1.0)
    {
        // Freando: sempre como um toca-discos (a trava de tom nao vale numa freada).
        brakeBlock (info, brake);
        info.buffer->applyGainRamp (info.startSample, info.numSamples, gainFrom, gainTo);
        return;
    }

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

void TempoSource::brakeBlock (const juce::AudioSourceChannelInfo& info, double brake)
{
    if (! isStretching())
    {
        resampler.setResamplingRatio (juce::jmax (0.02, ratio_.load() * brake));
        resampler.getNextAudioBlock (info);
        return;
    }

    // Com trava ou tom mudado: o SoundTouch muda velocidade e tom juntos (ate 1/4 da velocidade;
    // dali para baixo o volume ja esta sumindo).
    const double tempo = juce::jlimit (0.25, 4.0, ratio_.load() * brake);
    const double pitch = std::pow (2.0, semitones_.load() / 12.0) * tempo;

    if (tempo != appliedTempo)  { st->setTempo (tempo); appliedTempo = tempo; }
    if (pitch != appliedPitch)  { st->setPitch (pitch); appliedPitch = pitch; }

    wasStretching = true;
    stretchBlock (info, true);
}

void TempoSource::stretchBlock (const juce::AudioSourceChannelInfo& info, bool keepSettings)
{
    if (flushRequested.exchange (false))
        st->clear();

    // Com trava: so a velocidade muda (o tom fica). Sem trava, mas com o tom mudado: a velocidade
    // muda o tom tambem (como um toca-discos), mais os semitons escolhidos.
    const double tempo = keepSettings ? appliedTempo : juce::jlimit (0.25, 4.0, ratio_.load());

    if (! keepSettings)
    {
        const double shift = std::pow (2.0, semitones_.load() / 12.0);
        const double pitch = keyLock_.load() ? shift : shift * tempo;

        if (tempo != appliedTempo)  { st->setTempo (tempo); appliedTempo = tempo; }
        if (pitch != appliedPitch)  { st->setPitch (pitch); appliedPitch = pitch; }
    }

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
