#include "Mic.h"
#include "SoundTouch.h"

namespace cafdj
{
Mic::Mic() : shifter (std::make_unique<soundtouch::SoundTouch>()) {}
Mic::~Mic() = default;

void Mic::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int block = juce::jmax (512, maxBlock * 2);
    mono.setSize (1, block);
    wetL.setSize (1, block);
    wetR.setSize (1, block);

    // Reverb de sala pequena: presenca na voz, sem embolar.
    reverb.setSampleRate (rate);
    juce::Reverb::Parameters p;
    p.roomSize = 0.35f;
    p.damping = 0.55f;
    p.wetLevel = 0.22f;
    p.dryLevel = 0.0f;      // o seco entra a parte
    p.width = 0.8f;
    reverb.setParameters (p);
    reverb.reset();

    // Eco breve: 250 ms, discreto (o voluntario da RMX pediu mais sutil: menos repeticoes e mais baixo).
    echo.assign ((size_t) juce::roundToInt (rate * 0.25), 0.0f);
    echoPos = 0;

    // Tom: SoundTouch com janelas curtas (menos atraso na voz).
    shifter->setSampleRate ((unsigned int) juce::roundToInt (rate));
    shifter->setChannels (1);
    shifter->setSetting (SETTING_SEQUENCE_MS, 40);
    shifter->setSetting (SETTING_SEEKWINDOW_MS, 15);
    shifter->setSetting (SETTING_OVERLAP_MS, 8);
    shifter->setSetting (SETTING_USE_QUICKSEEK, 1);
    shifter->clear();
    shifterPitch = 0;
    energy[0] = energy[1] = 0.0f;
    channel = 0;
}

int Mic::nudgeVolume (int steps)
{
    const int v = juce::jlimit (-24, 12, gainDb.load() + 3 * steps);
    gainDb.store (v);
    return v;
}

int Mic::nudgePitch (int steps)
{
    const int v = juce::jlimit (-6, 6, pitch.load() + steps);
    pitch.store (v);
    return v;
}

void Mic::process (const float* const* in, int numIn, float* left, float* right, int n)
{
    if (numIn <= 0 || n <= 0 || n > mono.getNumSamples())
        return;

    // Qual entrada tem o microfone: a mais forte (a FLX4 pode mandar no canal 1 ou nos dois).
    for (int ch = 0; ch < juce::jmin (2, numIn); ++ch)
    {
        float sum = 0.0f;
        for (int i = 0; i < n; ++i)
            sum += in[ch][i] * in[ch][i];
        energy[ch] = 0.95f * energy[ch] + 0.05f * (sum / (float) n);
    }

    if (numIn > 1 && energy[1 - channel] > 4.0f * energy[channel] + 1.0e-9f)
        channel = 1 - channel;

    auto* m = mono.getWritePointer (0);
    juce::FloatVectorOperations::copy (m, in[channel], n);
    peak.store (juce::jmax (peak.load() * 0.9f, juce::FloatVectorOperations::findMaximum (m, n),
                            -juce::FloatVectorOperations::findMinimum (m, n)));

    // Tom (so quando mudado; voltar a zero limpa o que estava dentro).
    const int semis = pitch.load();

    if (semis != shifterPitch)
    {
        shifter->clear();
        shifter->setPitchSemiTones (semis);
        shifterPitch = semis;
    }

    if (semis != 0)
    {
        shifter->putSamples (m, (unsigned int) n);
        const int got = (int) shifter->receiveSamples (m, (unsigned int) n);
        if (got < n)
            juce::FloatVectorOperations::clear (m + got, n - got);     // comecinho, enquanto enche
    }

    // Eco breve (antes do reverb, como numa mesa).
    if (echoOn.load() && ! echo.empty())
    {
        for (int i = 0; i < n; ++i)
        {
            const float delayed = echo[(size_t) echoPos];
            echo[(size_t) echoPos] = m[i] + delayed * 0.22f;
            m[i] += delayed * 0.28f;
            echoPos = (echoPos + 1) % (int) echo.size();
        }
    }
    else if (! echo.empty())
    {
        std::fill (echo.begin(), echo.end(), 0.0f);
    }

    // Volume e mudo, em rampa (sem estalo).
    const float target = muted.load() ? 0.0f : juce::Decibels::decibelsToGain ((float) gainDb.load());
    const float from = currentGain;
    currentGain = target;

    for (int i = 0; i < n; ++i)
        m[i] *= from + (target - from) * (float) (i + 1) / (float) n;

    for (int i = 0; i < n; ++i)
    {
        left[i] += m[i];
        right[i] += m[i];
    }

    // Reverb: soma so o molhado (o seco ja entrou).
    if (reverbOn.load())
    {
        auto* wl = wetL.getWritePointer (0);
        auto* wr = wetR.getWritePointer (0);
        juce::FloatVectorOperations::copy (wl, m, n);
        juce::FloatVectorOperations::copy (wr, m, n);
        reverb.processStereo (wl, wr, n);
        juce::FloatVectorOperations::add (left, wl, n);
        juce::FloatVectorOperations::add (right, wr, n);
    }
    else if (reverbWasOn)
    {
        reverb.reset();
    }

    reverbWasOn = reverbOn.load();
}
}
