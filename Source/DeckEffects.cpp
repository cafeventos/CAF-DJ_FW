#include "DeckEffects.h"
#include "Speech.h"

namespace cafdj
{
namespace
{
    constexpr double filterCutoffHz  = 500.0;
    constexpr double filterQ         = 1.4;
    constexpr double echoSeconds     = 0.375;   // 3/8 de segundo; com BPM, vira tempo de batida
    constexpr float  echoFeedback    = 0.45f;
    constexpr float  echoLevel       = 0.55f;
    constexpr float  reverbLevel     = 0.6f;
}

DeckEffects::DeckEffects (juce::AudioSource& input)
    : source (input)
{
    for (auto& e : enabled)
        e.store (false);
}

juce::String DeckEffects::nameOf (Effect e)
{
    switch (e)
    {
        case filter:  return T ("Filtro");
        case echo:    return T ("Eco");
        case reverb:  return T ("Reverb");
        case numEffects: break;
    }

    return {};
}

bool DeckEffects::toggle (Effect e)
{
    const bool now = ! enabled[e].load();
    enabled[e].store (now);
    return now;
}

void DeckEffects::prepareToPlay (int samplesPerBlockExpected, double newSampleRate)
{
    source.prepareToPlay (samplesPerBlockExpected, newSampleRate);
    sampleRate = newSampleRate;

    for (auto& f : lowPass)
    {
        f.setCoefficients (juce::IIRCoefficients::makeLowPass (sampleRate, filterCutoffHz, filterQ));
        f.reset();
    }

    delaySamples = juce::jmax (1, (int) (echoSeconds * sampleRate));
    delayBuffer.setSize (2, delaySamples + 1);
    delayBuffer.clear();
    delayWrite = 0;

    juce::Reverb::Parameters p;
    p.roomSize = 0.78f;
    p.damping = 0.45f;
    p.wetLevel = 1.0f;
    p.dryLevel = 0.0f;
    p.width = 1.0f;
    reverbFx.setParameters (p);
    reverbFx.setSampleRate (sampleRate);
    reverbFx.reset();

    // Rampa de 30 ms para ligar e desligar sem estalos.
    for (auto* s : { &filterMix, &echoSend, &reverbSend })
        s->reset (sampleRate, 0.03);

    filterMix.setCurrentAndTargetValue (isOn (filter) ? 1.0f : 0.0f);
    echoSend.setCurrentAndTargetValue (isOn (echo) ? 1.0f : 0.0f);
    reverbSend.setCurrentAndTargetValue (isOn (reverb) ? 1.0f : 0.0f);

    scratch.setSize (2, juce::jmax (samplesPerBlockExpected, 512) * 2);
}

void DeckEffects::releaseResources()
{
    source.releaseResources();
}

void DeckEffects::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    source.getNextAudioBlock (info);

    auto& buffer = *info.buffer;
    const int start = info.startSample;
    const int n = info.numSamples;
    const int channels = juce::jmin (2, buffer.getNumChannels());

    if (n <= 0 || channels == 0)
        return;

    if (scratch.getNumSamples() < n)
        scratch.setSize (2, n, false, false, true);

    filterMix.setTargetValue (isOn (filter) ? 1.0f : 0.0f);
    echoSend.setTargetValue (isOn (echo) ? 1.0f : 0.0f);
    reverbSend.setTargetValue (isOn (reverb) ? 1.0f : 0.0f);

    // --- Filtro (mistura o som filtrado com o original, com rampa) ---
    if (filterMix.isSmoothing() || filterMix.getTargetValue() > 0.0f)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            scratch.copyFrom (ch, 0, buffer, ch, start, n);
            lowPass[ch].processSamples (scratch.getWritePointer (ch), n);
        }

        for (int i = 0; i < n; ++i)
        {
            const float m = filterMix.getNextValue();

            for (int ch = 0; ch < channels; ++ch)
            {
                auto* out = buffer.getWritePointer (ch, start);
                out[i] = out[i] * (1.0f - m) + scratch.getSample (ch, i) * m;
            }
        }
    }

    // --- Eco (o retorno continua mesmo depois de desligar, sumindo aos poucos) ---
    {
        int w = delayWrite;

        for (int i = 0; i < n; ++i)
        {
            const float send = echoSend.getNextValue();

            for (int ch = 0; ch < channels; ++ch)
            {
                auto* out = buffer.getWritePointer (ch, start);
                auto* line = delayBuffer.getWritePointer (ch);
                const float delayed = line[w];
                line[w] = out[i] * send + delayed * echoFeedback;
                out[i] += delayed * echoLevel;
            }

            if (++w >= delaySamples)
                w = 0;
        }

        delayWrite = w;
    }

    // --- Reverb (envia parte do som para a sala; a cauda continua ao desligar) ---
    {
        for (int i = 0; i < n; ++i)
        {
            const float send = reverbSend.getNextValue();

            for (int ch = 0; ch < 2; ++ch)
                scratch.setSample (ch, i, buffer.getSample (juce::jmin (ch, channels - 1), start + i) * send);
        }

        reverbFx.processStereo (scratch.getWritePointer (0), scratch.getWritePointer (1), n);

        for (int ch = 0; ch < channels; ++ch)
            buffer.addFrom (ch, start, scratch, ch, 0, n, reverbLevel);
    }
}
}
