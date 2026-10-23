#include "DeckEffects.h"
#include "Speech.h"

namespace cafdj
{
namespace
{
    constexpr double filterCutoffHz  = 500.0;
    constexpr double filterQ         = 1.4;
    constexpr float  echoFeedback    = 0.45f;
    constexpr float  echoLevel       = 0.55f;
    constexpr float  reverbLevel     = 0.32f;   // mais suave que antes (era 0.6)

    constexpr double lowSplitHz      = 250.0;
    constexpr double highSplitHz     = 4000.0;

    // Passos do EQ: +6, +3, 0, -3, -6, -9, -12, -18, -24 e corte total.

    constexpr double historySeconds  = 8.0;
}

DeckEffects::DeckEffects (juce::AudioSource& input)
    : source (input)
{
    for (auto& e : enabled)
        e.store (false);

    for (auto& d : eqDb)
        d.store (0.0f);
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

const int DeckEffects::echoSteps[DeckEffects::numEchoSteps] = { 125, 250, 375, 500, 750, 1000 };

juce::String DeckEffects::nudgeEchoTime (int direction)
{
    int nearest = 0;

    for (int i = 1; i < numEchoSteps; ++i)
        if (std::abs (echoSteps[i] - echoMs.load()) < std::abs (echoSteps[nearest] - echoMs.load()))
            nearest = i;

    echoMs.store (echoSteps[juce::jlimit (0, numEchoSteps - 1, nearest + direction)]);
    return juce::String (echoMs.load()) + T (" milissegundos");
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
float DeckEffects::gainForDb (float db)
{
    return db <= killDb + 1.0f ? 0.0f : juce::Decibels::decibelsToGain (db);
}

juce::String DeckEffects::nudgeEq (Band b, int direction)
{
    // Teclado: anda pelos passos +6, +3, 0, -3, -6, -9, -12, -18, -24, corte,
    // partindo do passo mais perto do valor atual (que pode ter vindo do knob da controladora).
    const float now = eqDb[b].load();
    int nearest = 0;

    for (int i = 1; i < numSteps; ++i)
        if (std::abs (steps[i] - now) < std::abs (steps[nearest] - now))
            nearest = i;

    const int next = juce::jlimit (0, numSteps - 1, nearest - direction);   // direcao -1 = para baixo
    eqDb[b].store (steps[next]);
    return eqText (b);
}

juce::String DeckEffects::setEqKnob (Band b, double value01)
{
    // Knob da controladora: centro = 0 dB; para a esquerda vai ate o corte; para a direita, ate +6 dB.
    const double v = juce::jlimit (0.0, 1.0, value01);
    float db;

    if (std::abs (v - 0.5) < 0.02)
        db = 0.0f;
    else if (v > 0.5)
        db = (float) (6.0 * (v - 0.52) / 0.48);
    else if (v < 0.03)
        db = killDb;
    else
        db = (float) (-26.0 * (0.48 - v) / 0.45);

    eqDb[b].store (juce::jmax (killDb, db));
    return eqText (b);
}

juce::String DeckEffects::eqText (Band b) const
{
    const float db = eqDb[b].load();

    if (db <= killDb + 1.0f)
        return T ("corte");

    const int rounded = juce::roundToInt (db);

    if (rounded == 0)
        return "0";

    return (rounded > 0 ? "+" : "") + juce::String (rounded);
}

bool DeckEffects::isEqFlat() const
{
    for (auto& d : eqDb)
        if (std::abs (d.load()) >= 0.5f)
            return false;

    return true;
}

void DeckEffects::resetEq()
{
    for (auto& d : eqDb)
        d.store (0.0f);
}

juce::String DeckEffects::setFilterKnob (double value)
{
    // Knob de filtro da controladora: centro desligado; esquerda abafa (passa-baixa), direita afina (passa-alta).
    float v = (float) juce::jlimit (-1.0, 1.0, value);

    if (std::abs (v) < 0.04f)
        v = 0.0f;

    sweep.store (v);

    if (std::abs (v) < 1.0e-6f)
        return T ("centro");

    return (v < 0 ? T ("esquerda ") : T ("direita ")) + juce::String (juce::roundToInt (std::abs (v) * 100.0f)) + "%";
}

//==============================================================================
double DeckEffects::startBackspin (double tempoRatio)
{
    backspinRequested.store (true);

    // Distancia percorrida para tras: a velocidade cai em linha reta do pico ate zero.
    return spinPeakSpeed * backspinSeconds * 0.5 * juce::jmax (0.1, tempoRatio);
}

//==============================================================================
void DeckEffects::resetState()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        lowPass[ch].reset();
        sweepFilter[ch].reset();

        for (auto* f : { &lowLP[ch], &lowHP[ch], &highLP[ch], &highHP[ch], &alignLP[ch], &alignHP[ch] })
        {
            f->a.reset();
            f->b.reset();
        }

        spinSmooth[ch] = 0.0f;
    }

    delayBuffer.clear();
    history.clear();
    reverbFx.reset();
}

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

    // Linha de atraso com espaco para ate 1 segundo; o tempo do Eco muda pelo Beat FX.
    delayBuffer.setSize (2, (int) (1.05 * sampleRate) + 1);
    delaySamples = juce::jmax (1, (int) (echoMs.load() / 1000.0 * sampleRate));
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
        eqGain[b].setCurrentAndTargetValue (gainForDb (eqDb[b].load()));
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
        eqGain[b].setTargetValue (gainForDb (eqDb[b].load()));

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

    filterMix.setTargetValue (isOn (filter) ? depth[filter].load() : 0.0f);

    // Tempo do Eco mudou (Beat FX, BEAT esquerda/direita).
    {
        const int wanted = juce::jlimit (1, delayBuffer.getNumSamples() - 1, (int) (echoMs.load() / 1000.0 * sampleRate));

        if (wanted != delaySamples)
        {
            delaySamples = wanted;
            delayWrite = delayWrite % delaySamples;
        }
    }
    echoSend.setTargetValue (isOn (echo) ? 1.0f : 0.0f);
    reverbSend.setTargetValue (isOn (reverb) ? 1.0f : 0.0f);

    // --- Knob de filtro da controladora (passa-baixa ou passa-alta que varre) ---
    {
        const float v = sweep.load();

        if (std::abs (v) > 1.0e-6f)
        {
            const auto coeffs = v < 0.0f
                ? juce::IIRCoefficients::makeLowPass  (sampleRate, 20000.0 * std::pow (200.0 / 20000.0, (double) -v), 0.9)
                : juce::IIRCoefficients::makeHighPass (sampleRate, 20.0 * std::pow (5000.0 / 20.0, (double) v), 0.9);

            const bool typeChanged = (v < 0.0f) != sweepWasLowPass;
            sweepWasLowPass = v < 0.0f;

            for (int ch = 0; ch < channels; ++ch)
            {
                sweepFilter[ch].setCoefficients (coeffs);

                if (typeChanged || ! sweepActive)
                    sweepFilter[ch].reset();

                sweepFilter[ch].processSamples (buffer.getWritePointer (ch, start), n);
            }

            sweepActive = true;
        }
        else
        {
            sweepActive = false;
        }
    }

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
                out[i] += delayed * echoLevel * depth[echo].load (std::memory_order_relaxed);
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
            buffer.addFrom (ch, start, scratch, ch, 0, n, reverbLevel * depth[reverb].load());
    }
}
}
