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
    constexpr float  reverbLevel     = 0.32f;   // mais suave que antes (era 0.6)

    constexpr double lowSplitHz      = 250.0;
    constexpr double highSplitHz     = 4000.0;

    // Passos do EQ: +6, +3, 0, -3, -6, -9, -12, -18, -24 e corte total.
    constexpr int maxBoostStep = 2;             // ate +6 dB
    constexpr int killStep     = -7;            // ultimo passo para baixo = corte
    const float stepDb[] = { 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f, -24.0f };

    constexpr double historySeconds  = 8.0;
}

DeckEffects::DeckEffects (juce::AudioSource& input)
    : source (input)
{
    for (auto& e : enabled)
        e.store (false);

    for (auto& s : eqStep)
        s.store (0);
}

//==============================================================================
juce::String DeckEffects::nameOf (Effect e)
{
    switch (e)
    {
        case filter:     return T ("Filtro");
        case echo:       return T ("Eco");
        case reverb:     return T ("Reverb");
        case numEffects: break;
    }

    return {};
}

juce::String DeckEffects::nameOf (Band b)
{
    switch (b)
    {
        case high:     return T ("Agudo");
        case mid:      return T ("Médio");
        case low:      return T ("Grave");
        case numBands: break;
    }

    return {};
}

bool DeckEffects::toggle (Effect e)
{
    const bool now = ! enabled[e].load();
    enabled[e].store (now);
    return now;
}

void DeckEffects::allEffectsOff()
{
    for (auto& e : enabled)
        e.store (false);
}

//==============================================================================
float DeckEffects::gainForStep (int step)
{
    if (step <= killStep)
        return 0.0f;

    if (step > 0)
        return juce::Decibels::decibelsToGain (3.0f * (float) step);

    return juce::Decibels::decibelsToGain (stepDb[-step]);
}

juce::String DeckEffects::nudgeEq (Band b, int direction)
{
    const int now = juce::jlimit (killStep, maxBoostStep, eqStep[b].load() + direction);
    eqStep[b].store (now);
    return eqText (b);
}

juce::String DeckEffects::eqText (Band b) const
{
    const int step = eqStep[b].load();

    if (step <= killStep)
        return T ("corte");

    if (step == 0)
        return "0";

    const float db = step > 0 ? 3.0f * (float) step : stepDb[-step];
    return (db > 0 ? "+" : "") + juce::String (juce::roundToInt (db));
}

bool DeckEffects::isEqFlat() const
{
    for (auto& s : eqStep)
        if (s.load() != 0)
            return false;

    return true;
}

void DeckEffects::resetEq()
{
    for (auto& s : eqStep)
        s.store (0);
}

//==============================================================================
double DeckEffects::startBackspin (double tempoRatio)
{
    backspinRequested.store (true);

    // Distancia percorrida para tras: a velocidade cai em linha reta do pico ate zero.
    return spinPeakSpeed * backspinSeconds * 0.5 * juce::jmax (0.1, tempoRatio);
}

//==============================================================================
void DeckEffects::prepareToPlay (int samplesPerBlockExpected, double newSampleRate)
{
    source.prepareToPlay (samplesPerBlockExpected, newSampleRate);
    sampleRate = newSampleRate;

    for (int ch = 0; ch < 2; ++ch)
    {
        lowPass[ch].setCoefficients (juce::IIRCoefficients::makeLowPass (sampleRate, filterCutoffHz, filterQ));
        lowPass[ch].reset();

        const auto lp250 = juce::IIRCoefficients::makeLowPass  (sampleRate, lowSplitHz, 0.7071);
        const auto hp250 = juce::IIRCoefficients::makeHighPass (sampleRate, lowSplitHz, 0.7071);
        const auto lp4k  = juce::IIRCoefficients::makeLowPass  (sampleRate, highSplitHz, 0.7071);
        const auto hp4k  = juce::IIRCoefficients::makeHighPass (sampleRate, highSplitHz, 0.7071);

        lowLP[ch].set (lp250);
        lowHP[ch].set (hp250);
        highLP[ch].set (lp4k);
        highHP[ch].set (hp4k);
        alignLP[ch].set (lp4k);
        alignHP[ch].set (hp4k);
    }

    delaySamples = juce::jmax (1, (int) (echoSeconds * sampleRate));
    delayBuffer.setSize (2, delaySamples + 1);
    delayBuffer.clear();
    delayWrite = 0;

    juce::Reverb::Parameters p;
    p.roomSize = 0.42f;   // sala menor (era 0.78, depois 0.70)
    p.damping = 0.6f;     // cauda mais curta e menos brilhante
    p.wetLevel = 1.0f;
    p.dryLevel = 0.0f;
    p.width = 1.0f;
    reverbFx.setParameters (p);
    reverbFx.setSampleRate (sampleRate);
    reverbFx.reset();

    // Rampas para ligar, desligar e mudar o EQ sem estalos.
    for (auto* s : { &filterMix, &echoSend, &reverbSend })
        s->reset (sampleRate, 0.03);

    filterMix.setCurrentAndTargetValue (isOn (filter) ? 1.0f : 0.0f);
    echoSend.setCurrentAndTargetValue (isOn (echo) ? 1.0f : 0.0f);
    reverbSend.setCurrentAndTargetValue (isOn (reverb) ? 1.0f : 0.0f);

    for (int b = 0; b < numBands; ++b)
    {
        eqGain[b].reset (sampleRate, 0.04);
        eqGain[b].setCurrentAndTargetValue (gainForStep (eqStep[b].load()));
    }

    history.setSize (2, (int) (historySeconds * sampleRate));
    history.clear();
    historyWrite = 0;
    backspinActive.store (false);

    const int blockRoom = juce::jmax (samplesPerBlockExpected, 512) * 2;
    scratch.setSize (2, blockRoom);
    bands.setSize (4, blockRoom);
}

void DeckEffects::releaseResources()
{
    source.releaseResources();
}

//==============================================================================
void DeckEffects::processEq (juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    for (int b = 0; b < numBands; ++b)
        eqGain[b].setTargetValue (gainForStep (eqStep[b].load()));

    // O som passa sempre pelo crossover, mesmo com o EQ em 0: assim nao ha estalo
    // quando o DJ comeca a mexer. Com tudo em 0, a soma das bandas mantem o volume igual.
    for (int i = 0; i < n; ++i)
    {
        const float gHigh = eqGain[high].getNextValue();
        const float gMid  = eqGain[mid].getNextValue();
        const float gLow  = eqGain[low].getNextValue();

        for (int ch = 0; ch < channels; ++ch)
        {
            auto* out = buffer.getWritePointer (ch, start);
            const float x = out[i];

            float lo = lowLP[ch].process (x);
            const float rest = lowHP[ch].process (x);
            const float md = highLP[ch].process (rest);
            const float hi = highHP[ch].process (rest);

            // Alinha a fase do grave com as outras bandas (passa-tudo em 4 kHz).
            lo = alignLP[ch].process (lo) + alignHP[ch].process (lo);

            out[i] = lo * gLow + md * gMid + hi * gHigh;
        }
    }
}

void DeckEffects::recordHistory (const juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    const int size = history.getNumSamples();

    if (size == 0)
        return;

    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
            history.setSample (ch, historyWrite, buffer.getSample (juce::jmin (ch, channels - 1), start + i));

        if (++historyWrite >= size)
            historyWrite = 0;
    }
}

void DeckEffects::processBackspin (juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    const int size = history.getNumSamples();
    const float accel = (float) (0.08 * sampleRate);   // empurrao da mao: ~80 ms ate a velocidade maxima

    for (int i = 0; i < n; ++i)
    {
        float out[2] = { 0.0f, 0.0f };

        if (spinSample < spinLength && size > 0)
        {
            const float t = (float) spinSample;
            const float rise = juce::jmin (1.0f, t / accel);
            const float fall = 1.0f - t / (float) spinLength;
            const float speed = spinPeakSpeed * rise * fall;

            spinReadPos -= speed;

            while (spinReadPos < 0.0)
                spinReadPos += size;

            const int i0 = (int) spinReadPos % size;
            const int i1 = (i0 + 1) % size;
            const float frac = (float) (spinReadPos - std::floor (spinReadPos));

            // Some aos poucos no ultimo quarto do giro, numa curva suave, para nao estalar.
            const float fade = fall < 0.25f ? std::sin (fall / 0.25f * juce::MathConstants<float>::halfPi) : 1.0f;

            // Na velocidade alta, suaviza o som (como o vinil "embolando"), sem chiado.
            const float smooth = 1.0f / juce::jmax (1.0f, speed);

            for (int ch = 0; ch < 2; ++ch)
            {
                const float raw = history.getSample (ch, i0) * (1.0f - frac) + history.getSample (ch, i1) * frac;
                spinSmooth[ch] += smooth * (raw - spinSmooth[ch]);
                out[ch] = spinSmooth[ch] * fade;
            }

            ++spinSample;
        }

        for (int ch = 0; ch < channels; ++ch)
            buffer.setSample (ch, start + i, out[juce::jmin (ch, 1)]);
    }

    if (spinSample >= spinLength)
        backspinActive.store (false);
}

//==============================================================================
void DeckEffects::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    auto& buffer = *info.buffer;
    const int start = info.startSample;
    const int n = info.numSamples;
    const int channels = juce::jmin (2, buffer.getNumChannels());

    if (n <= 0 || channels == 0)
    {
        source.getNextAudioBlock (info);
        return;
    }

    if (scratch.getNumSamples() < n)
    {
        scratch.setSize (2, n, false, false, true);
        bands.setSize (4, n, false, false, true);
    }

    if (backspinRequested.exchange (false))
    {
        spinReadPos = (double) historyWrite - 1.0;
        spinSample = 0;

        const int last = (historyWrite - 1 + history.getNumSamples()) % juce::jmax (1, history.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            spinSmooth[ch] = history.getNumSamples() > 0 ? history.getSample (ch, last) : 0.0f;
        spinLength = juce::jmax (1, (int) (backspinSeconds * sampleRate));
        backspinActive.store (true);
    }

    if (backspinActive.load())
    {
        // Durante o backspin, o deck fica parado e o som vem do que acabou de tocar, ao contrario.
        source.getNextAudioBlock (info);
        processBackspin (buffer, start, n, channels);

        // O equalizador continua trabalhando durante o backspin. Antes ele ficava parado e,
        // ao terminar o giro, soltava de uma vez o resto de som guardado: era a "picotada".
        processEq (buffer, start, n, channels);
    }
    else
    {
        source.getNextAudioBlock (info);
        processEq (buffer, start, n, channels);
        recordHistory (buffer, start, n, channels);
    }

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
