#include "PadFx2.h"
#include "Lang.h"
#include <cmath>

namespace cafdj
{
namespace
{
    // Pan: de 4 batidas (devagar) a 1/4 de batida (rapido); Cut: de 2 batidas a 1/8.
    constexpr double panBeats[PadFx2::numSpeeds] = { 4.0, 2.0, 1.0, 0.5, 0.25 };
    constexpr double cutBeats[PadFx2::numSpeeds] = { 2.0, 1.0, 0.5, 0.25, 0.125 };

    // Beatgrid (beta2, pelas gravacoes do VirtualDJ que o DJ mandou em 07/12, uma faixa a 128 BPM): cada
    // batida e dividida em 4 pedacos (1/4 de batida cada) e os pedacos saem nesta ordem, batida por
    // batida, com a musica andando por baixo. O VirtualDJ tocou 1-2-1-1: a primeira metade da batida
    // normal e depois o comeco da batida duas vezes. Um pedaco so repete o que ja tocou NESTA batida
    // (numero menor ou igual ao da posicao): por isso nao ha "4-3-2-1".
    constexpr int patterns[PadFx2::numPatterns][4] = { { 0, 1, 0, 0 },     // 1-2-1-1 (o do VirtualDJ; padrao)
                                                       { 0, 0, 0, 0 },     // 1-1-1-1
                                                       { 0, 1, 0, 1 },     // 1-2-1-2
                                                       { 0, 0, 1, 1 },     // 1-1-2-2
                                                       { 0, 1, 2, 0 } };   // 1-2-3-1

    constexpr double maxBeatSeconds = 2.1;      // o BPM vale de 30 a 300
    constexpr int gridFade = 48;                // ~1 ms nas pontas de cada pedaco: sem estalo

    int stepFor (float depth, int steps)        { return juce::jlimit (0, steps - 1, juce::roundToInt (depth * (float) (steps - 1))); }

    juce::String beatsText (double beats)
    {
        if (beats >= 2.0)   return tr (Txt::Fx2BeatsMany, juce::roundToInt (beats));
        if (beats >= 1.0)   return tr (Txt::Fx2BeatOne);
        return tr (Txt::Fx2BeatFraction, "1/" + juce::String (juce::roundToInt (1.0 / beats)));
    }
}

juce::String PadFx2::nameOf (Effect e)
{
    switch (e)
    {
        case beatgrid:   return tr (Txt::FxBeatgrid);
        case pan:        return tr (Txt::FxPan);
        case noise:      return tr (Txt::FxNoise);
        case cut:        return tr (Txt::FxCut);
        case crush:      return tr (Txt::FxCrush);
        case gate:       return tr (Txt::FxGate);
        case distortion: return tr (Txt::FxDistortion);
        case pitch:      return tr (Txt::FxPitch);
        case phonevox:   return "Phonevox";
        case numEffects: break;
    }

    return {};
}

void PadFx2::setOn (Effect e, bool on)
{
    enabled[e].store (on);
    updatePitch();
}

void PadFx2::allOff()
{
    for (auto& e : enabled)
        e.store (false);

    updatePitch();
}

void PadFx2::setDepth (Effect e, float d)
{
    depth[e].store (juce::jlimit (0.0f, 1.0f, d));
    updatePitch();
}

void PadFx2::updatePitch()
{
    pitchNow.store (isOn (pitch) ? semitonesFor (getDepth (pitch)) : 0);
}

double PadFx2::cycleBeats (Effect e, float d)
{
    const int i = stepFor (d, numSpeeds);
    return e == pan ? panBeats[i] : cutBeats[i];
}

int PadFx2::semitonesFor (float d)      { return juce::jlimit (-6, 6, juce::roundToInt (juce::jlimit (0.0f, 1.0f, d) * 12.0f) - 6); }
int PadFx2::patternFor (float d)        { return stepFor (d, numPatterns); }
int PadFx2::patternBeat (int p, int s)  { return patterns[juce::jlimit (0, numPatterns - 1, p)][juce::jlimit (0, 3, s)]; }

juce::String PadFx2::patternName (int p)
{
    juce::String s;

    for (int i = 0; i < 4; ++i)
        s << (i > 0 ? "-" : "") << patternBeat (p, i) + 1;

    return s;
}

juce::String PadFx2::valueText (Effect e) const
{
    switch (e)
    {
        case pan:
        case cut:
            return beatsText (cycleBeats (e, getDepth (e)));

        case pitch:
        {
            const int s = semitonesFor (getDepth (pitch));
            const juce::String n = (s > 0 ? "+" : "") + juce::String (s);
            return std::abs (s) == 1 ? tr (Txt::Fx2Semitone, n) : tr (Txt::Fx2Semitones, n);
        }

        case beatgrid:
            return tr (Txt::Fx2Pattern, patternName (patternFor (getDepth (beatgrid))));

        default:
            return {};
    }
}

//==============================================================================
void PadFx2::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    beatBuf.setSize (2, (int) (maxBeatSeconds * sampleRate) + 1);
    scratch.setSize (2, 8192);
    beatBuf.clear();
    gridState = gridOff;

    for (int e = 0; e < numEffects; ++e)
    {
        wet[e].reset (sampleRate, e == noise ? 0.05 : 0.01);
        wet[e].setCurrentAndTargetValue (0.0f);
        wasOn[e] = false;
        since[e] = 0;
    }

    for (auto& f : noiseFilter)
        f.reset();

    cutGain = gateGain = distGain = 1.0f;
    distLow[0] = distLow[1] = 0.0f;
}

void PadFx2::processBeatgrid (juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    const int p = patternFor (getDepth (beatgrid));
    const int quarter = juce::jmax (1, gridBeat / 4);

    for (int i = 0; i < n; ++i)
    {
        if (gridState == gridWaiting && --gridWait <= 0)
        {
            gridState = gridRunning;        // chegou a batida: comeca
            gridPos = 0;
            wet[beatgrid].setTargetValue (1.0f);
        }

        const float w = wet[beatgrid].getNextValue();

        if (gridState != gridRunning)
            continue;

        // O pedaco desta posicao e de onde ele vem (da batida que esta tocando agora).
        const int slot = juce::jmin (3, gridPos / quarter);
        const int off = gridPos - slot * quarter;
        const int from = patternBeat (p, slot);
        const int src = juce::jmin (from * quarter + off, gridPos);
        const float edge = juce::jlimit (0.0f, 1.0f, (float) juce::jmin (gridFade, off, quarter - 1 - off) / (float) gridFade);

        for (int ch = 0; ch < channels; ++ch)
        {
            const float live = buffer.getSample (ch, start + i);
            beatBuf.setSample (juce::jmin (ch, 1), gridPos, live);

            if (from != slot)
                buffer.setSample (ch, start + i, live * (1.0f - w) + beatBuf.getSample (juce::jmin (ch, 1), src) * edge * w);
        }

        if (++gridPos >= gridBeat)
            gridPos = 0;
    }

    if (! isOn (beatgrid) && ! wet[beatgrid].isSmoothing())
        gridState = gridOff;
}

void PadFx2::process (juce::AudioBuffer<float>& buffer, int start, int n, int channels, double beatSeconds, double beatsAtStart)
{
    if (beatBuf.getNumSamples() == 0 || n <= 0 || channels <= 0)
        return;

    const int beatLen = beatSeconds > 0.0 ? juce::roundToInt (beatSeconds * sampleRate) : 0;
    bool anything = false;

    for (int e = 0; e < numEffects; ++e)
    {
        if (e == pitch)
            continue;           // o Pitch e feito pelo TempoSource

        const bool on = isOn ((Effect) e) && (beatLen > 0 || ! needsBpm ((Effect) e));

        if (on && ! wasOn[e])
        {
            since[e] = 0;

            if (e == beatgrid && beatLen < beatBuf.getNumSamples())
            {
                // Como no VirtualDJ, comeca na proxima batida do grid da faixa (sem o grid: na hora).
                gridBeat = beatLen;
                gridState = gridWaiting;
                gridWait = 0;

                if (std::isfinite (beatsAtStart))
                {
                    const double frac = beatsAtStart - std::floor (beatsAtStart);
                    gridWait = frac < 0.02 ? 0 : juce::roundToInt ((1.0 - frac) * beatLen);
                }
            }

            if (e == noise)
            {
                noiseRise = 0.0;
                for (auto& f : noiseFilter)
                    f.reset();
                noisePower[0] = noisePower[1] = 1.0f / 3.0f;
            }
        }

        wasOn[e] = on;
        if (e != beatgrid || ! on)
            wet[e].setTargetValue (on ? 1.0f : 0.0f);       // o Beatgrid liga o som quando chega a batida
        anything = anything || on || wet[e].isSmoothing() || wet[e].getCurrentValue() > 0.0f;
    }

    if (! anything)
        return;

    // Sem BPM (a faixa trocou, por exemplo): o ritmo continua com o ultimo valor ate sumir.
    const int beat = beatLen > 0 ? beatLen : juce::roundToInt (sampleRate * 0.5);
    auto cycleOf = [beat] (double beats) { return (juce::int64) juce::jmax (2.0, beats * beat); };
    auto active = [this] (int e) { return wet[e].isSmoothing() || wet[e].getCurrentValue() > 0.0f; };

    // --- Beatgrid ---
    if (gridState != gridOff)
        processBeatgrid (buffer, start, n, channels);

    // --- Phonevox (DJUCED: varios EQs fazem som de telefone ou megafone; o knob vai do medio ao agudo) ---
    if (active (phonevox))
    {
        const double centro = 900.0 * std::pow (2600.0 / 900.0, (double) getDepth (phonevox));
        const auto hp = juce::IIRCoefficients::makeHighPass (sampleRate, centro * 0.45, 0.9);
        const auto lp = juce::IIRCoefficients::makeLowPass (sampleRate, juce::jmin (centro * 3.2, sampleRate * 0.45), 0.9);
        const auto pk = juce::IIRCoefficients::makePeakFilter (sampleRate, centro, 1.2, 2.0f);
        double inEnergy = 0.0, outEnergy = 0.0;

        for (int ch = 0; ch < juce::jmin (channels, 2); ++ch)
        {
            phoneHP[ch].setCoefficients (hp);
            phoneLP[ch].setCoefficients (lp);
            phonePeak[ch].setCoefficients (pk);
        }

        scratch.setSize (2, n, false, false, true);

        for (int ch = 0; ch < juce::jmin (channels, 2); ++ch)
            for (int i = 0; i < n; ++i)
            {
                const float x = buffer.getSample (ch, start + i);
                // Um pouco de saturacao: o alto-falante pequeno do telefone.
                const float y = std::tanh (2.0f * phonePeak[ch].processSingleSampleRaw (
                                    phoneLP[ch].processSingleSampleRaw (phoneHP[ch].processSingleSampleRaw (x)))) * 0.5f;
                scratch.setSample (ch, i, y);
                inEnergy += (double) x * x;
                outEnergy += (double) y * y;
            }

        // O volume acompanha o do som original (bloco a bloco), como na Distortion.
        const float target = outEnergy > 1.0e-9 ? juce::jlimit (0.1f, 8.0f, (float) std::sqrt (inEnergy / outEnergy)) : phoneGain;
        const float gainStart = phoneGain;
        phoneGain += (target - phoneGain) * 0.3f;

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[phonevox].getNextValue();
            const float g = gainStart + (phoneGain - gainStart) * (float) i / (float) n;

            for (int ch = 0; ch < juce::jmin (channels, 2); ++ch)
            {
                const float x = buffer.getSample (ch, start + i);
                buffer.setSample (ch, start + i, x * (1.0f - w) + scratch.getSample (ch, i) * g * w);
            }
        }
    }

    // --- Crush: menos bits e menos amostras ---
    if (active (crush))
    {
        const float d = getDepth (crush);
        const float steps = std::pow (2.0f, 11.0f - 8.0f * d);     // 12 bits (0) a 4 bits (1)
        const int hold = 1 + juce::roundToInt (15.0f * d);          // segura de 1 a 16 amostras

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[crush].getNextValue();
            const bool take = ++crushCount >= hold;

            if (take)
                crushCount = 0;

            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = buffer.getSample (ch, start + i);

                if (take)
                    crushHeld[ch] = std::round (x * steps) / steps;

                buffer.setSample (ch, start + i, x * (1.0f - w) + crushHeld[ch] * w);
            }
        }
    }

    // --- Distortion: satura, com o volume igual ao do som sem efeito ---
    // 0.76-beta1 (teste do DJ em 07/12): "comeca muito forte e ao usarmos o Level fica incomodo". Antes o
    // knob ia de 1 a 30 vezes de ganho e o padrao (o meio) ja era 15 vezes, com os trechos baixos
    // subindo muito. Agora: de 1 a 8 vezes, comeca em 0,3 (uns 3 vezes), o volume acompanha o do som
    // original (bloco a bloco) e um filtro tira o chiado agudo que a saturacao cria.
    if (active (distortion))
    {
        const float g = 1.0f + 7.0f * getDepth (distortion);
        // 0.76-beta2 (DJ, 07/12: "ainda um pouquinho forte"; escolheu C): sempre um pouco do som limpo junto,
        // em todo o knob: 40% distorcido no zero, 80% no maximo (no padrao 0,3: 52%).
        const float mix = 0.4f + 0.4f * getDepth (distortion);
        const float k = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 6000.0f / (float) sampleRate);
        double inEnergy = 0.0, outEnergy = 0.0;

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = buffer.getSample (ch, start + i);
                const float y = std::tanh (g * x);
                inEnergy += (double) x * x;
                outEnergy += (double) y * y;
            }

        const float target = outEnergy > 1.0e-9 ? juce::jlimit (0.05f, 1.0f, (float) std::sqrt (inEnergy / outEnergy)) : distGain;
        const float gainStart = distGain;
        distGain += (target - distGain) * 0.5f;

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[distortion].getNextValue();
            const float gain = gainStart + (distGain - gainStart) * (float) i / (float) n;

            for (int ch = 0; ch < juce::jmin (channels, 2); ++ch)
            {
                const float x = buffer.getSample (ch, start + i);
                distLow[ch] += (std::tanh (g * x) - distLow[ch]) * k;
                const float d = w * mix;     // parte distorcida; o resto e o som limpo
                buffer.setSample (ch, start + i, x * (1.0f - d) + distLow[ch] * gain * d);
            }
        }
    }

    // --- Cut: o som some e volta, metade do ciclo cada ---
    if (active (cut))
    {
        const auto cycle = cycleOf (cycleBeats (cut, getDepth (cut)));
        const float k = 1.0f - std::exp (-1.0f / (0.002f * (float) sampleRate));   // 2 ms, sem estalo

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[cut].getNextValue();
            const float target = (since[cut] % cycle) < cycle / 2 ? 1.0f : 0.0f;
            cutGain += (target - cutGain) * k;
            ++since[cut];

            const float g = 1.0f - w * (1.0f - cutGain);
            for (int ch = 0; ch < channels; ++ch)
                buffer.setSample (ch, start + i, buffer.getSample (ch, start + i) * g);
        }
    }

    // --- Gate: a musica pulsa a cada 1/4 de batida (bate forte e cai) ---
    if (active (gate))
    {
        const auto cycle = cycleOf (0.25);
        const float amount = 0.3f + 0.7f * getDepth (gate);
        const float k = 1.0f - std::exp (-1.0f / (0.001f * (float) sampleRate));

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[gate].getNextValue();
            const float phase = (float) (since[gate] % cycle) / (float) cycle;
            ++since[gate];
            const float env = (1.0f - phase) * (1.0f - phase);
            gateGain += ((1.0f - amount * (1.0f - env)) - gateGain) * k;

            const float g = 1.0f - w * (1.0f - gateGain);
            for (int ch = 0; ch < channels; ++ch)
                buffer.setSample (ch, start + i, buffer.getSample (ch, start + i) * g);
        }
    }

    // --- Pan: o som vai de um lado para o outro ---
    if (active (pan) && channels >= 2)
    {
        const auto cycle = cycleOf (cycleBeats (pan, getDepth (pan)));

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[pan].getNextValue();
            const float phase = (float) (since[pan] % cycle) / (float) cycle;
            ++since[pan];

            const float p = 0.5f + 0.5f * w * std::sin (juce::MathConstants<float>::twoPi * phase);
            const float theta = p * juce::MathConstants<float>::halfPi;
            buffer.setSample (0, start + i, buffer.getSample (0, start + i) * std::cos (theta) * juce::MathConstants<float>::sqrt2);
            buffer.setSample (1, start + i, buffer.getSample (1, start + i) * std::sin (theta) * juce::MathConstants<float>::sqrt2);
        }
    }

    // --- Noise: o chiado sobe (o filtro abre e o volume cresce) em 4 batidas ---
    // 0.76-beta2 (DJ, 07/12: "ainda fraquinho"; escolheu B + C): o filtro sobe so ate 2,5 kHz (antes 8 kHz,
    // e sobrava so o agudo) e o volume do chiado e compensado enquanto o filtro abre (o filtro nao "come" o som).
    if (active (noise))
    {
        const double riseSeconds = beatLen > 0 ? 4.0 * beatSeconds : 2.0;
        noiseRise = juce::jmin (1.0, noiseRise + n / (riseSeconds * sampleRate));
        const double cutoff = 200.0 * std::pow (12.5, noiseRise);       // 200 Hz ate 2,5 kHz
        const auto c = juce::IIRCoefficients::makeHighPass (sampleRate, juce::jmin (cutoff, sampleRate * 0.45), 0.7);

        for (auto& f : noiseFilter)
            f.setCoefficients (c);

        // 0.76-beta1 (DJ, 07/12): "quase nao se percebe"; antes 0,04 a 0,24 e comecava em 30%. Agora bem mais alto.
        const float level = (0.1f + 0.5f * getDepth (noise)) * (float) (0.5 + 0.5 * noiseRise);

        // Compensacao: a energia do chiado filtrado e medida (media de uns 50 ms) e levada de volta a do
        // chiado sem filtro (1/3, a de um ruido de -1 a 1).
        const float media = 1.0f - std::exp (-1.0f / (0.05f * (float) sampleRate));

        for (int i = 0; i < n; ++i)
        {
            const float w = wet[noise].getNextValue();

            for (int ch = 0; ch < juce::jmin (channels, 2); ++ch)
            {
                const float v = noiseFilter[ch].processSingleSampleRaw (random.nextFloat() * 2.0f - 1.0f);
                noisePower[ch] += (v * v - noisePower[ch]) * media;
                const float comp = juce::jlimit (1.0f, 4.0f, std::sqrt ((1.0f / 3.0f) / juce::jmax (1.0e-6f, noisePower[ch])));
                buffer.setSample (ch, start + i, buffer.getSample (ch, start + i) + v * comp * level * w);
            }
        }
    }
}
}
