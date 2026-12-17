#include "DeckEffects.h"
#include "Settings.h"
#include "Lang.h"
#include "Speech.h"
#include <cmath>

namespace cafdj
{
namespace
{
    constexpr double filterCutoffHz  = 400.0;    // Filtro LP: ponto final do corte
    constexpr double filterQ         = 1.1;
    constexpr double highPassHz      = 1500.0;
    // Flanger e Phaser: o volume do som com efeito e acertado sozinho para ficar igual ao da musica
    // (antes, 0,6 e 0,55 fixos: o flanger abaixava o volume, e o phaser tinha picos acima da musica).
    constexpr float  flangerLevel    = 1.0f;
    constexpr float  phaserLevel     = 0.95f;
    constexpr float  echoFeedback    = 0.45f;
    constexpr float  echoLevel       = 0.55f;
    constexpr float  reverbLevel     = 0.32f;   // mais suave que antes (era 0.6)

    constexpr double lowSplitHz      = 250.0;
    constexpr double highSplitHz     = 4000.0;

    // Passos do EQ: +6, +3, 0, -3, -6, -9, -12, -18, -24 e corte total (ou -26, com a escala "Equalizador").

    constexpr double historySeconds  = 8.0;
}

DeckEffects::DeckEffects (juce::AudioSource& input)
    : source (input)
{
    for (auto& e : enabled)
        e.store (false);

    for (auto& d : eqDb)
        d.store (0.0f);

    lerEscalaDoConfig();
}

//==============================================================================
juce::String DeckEffects::nameOf (Effect e)
{
    switch (e)
    {
        case filter:     return tr (Txt::FxFilterLP);
        case echo:       return tr (Txt::FxEcho);
        case reverb:     return tr (Txt::FxReverb);
        case highPass:   return tr (Txt::FxFilterHP);
        case flanger:    return tr (Txt::FxFlanger);
        case phaser:     return tr (Txt::FxPhaser);
        case loopOut:    return tr (Txt::FxLoopOut);
        case numEffects: break;
    }

    return {};
}

namespace
{
    /** De 0 a 0,5 vai de a ate b; de 0,5 a 1, de b ate c. */
    float twoSlopes (float x, float a, float b, float c)
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        return x <= 0.5f ? a + (b - a) * (x / 0.5f) : b + (c - b) * ((x - 0.5f) / 0.5f);
    }
}

float DeckEffects::flangerMixFor (float intensity)      { return twoSlopes (intensity, 0.20f, 0.72f, 1.0f); }
float DeckEffects::phaserFeedbackFor (float intensity)  { return twoSlopes (intensity, 0.70f, 0.92f, 0.96f); }

juce::String DeckEffects::nameOf (Band b)
{
    switch (b)
    {
        case high:     return tr (Txt::BandHigh);
        case mid:      return tr (Txt::BandMid);
        case low:      return tr (Txt::BandLow);
        case numBands: break;
    }

    return {};
}

const int DeckEffects::echoSteps[DeckEffects::numEchoSteps] = { 125, 250, 375, 500, 750, 1000 };
const double DeckEffects::echoBeats[DeckEffects::numEchoBeats] = { 0.125, 0.25, 0.5, 0.75, 1.0, 2.0 };

juce::String DeckEffects::nudgeEchoTime (int direction)
{
    // Com o BPM: em batidas (o eco cai no ritmo da musica).
    if (beatSeconds.load() > 0.0)
    {
        const int i = juce::jlimit (0, numEchoBeats - 1, echoBeatIndex.load() + direction);
        echoBeatIndex.store (i);
        static const char* fractions[] = { "1/8", "1/4", "1/2", "3/4" };

        if (i < 4)
            return tr (Txt::EchoBeatFraction, fractions[i]);

        return i == 4 ? tr (Txt::EchoBeatOne) : tr (Txt::EchoBeatsMany, 2);
    }

    int nearest = 0;

    for (int i = 1; i < numEchoSteps; ++i)
        if (std::abs (echoSteps[i] - echoMs.load()) < std::abs (echoSteps[nearest] - echoMs.load()))
            nearest = i;

    echoMs.store (echoSteps[juce::jlimit (0, numEchoSteps - 1, nearest + direction)]);
    return tr (Txt::EchoTime, echoMs.load());
}

int DeckEffects::echoStep() const
{
    if (beatSeconds.load() > 0.0)
        return echoBeatIndex.load();

    int nearest = 0;

    for (int i = 1; i < numEchoSteps; ++i)
        if (std::abs (echoSteps[i] - echoMs.load()) < std::abs (echoSteps[nearest] - echoMs.load()))
            nearest = i;

    return nearest;
}

void DeckEffects::setEchoStep (int step)
{
    if (beatSeconds.load() > 0.0)
        echoBeatIndex.store (juce::jlimit (0, numEchoBeats - 1, step));
    else
        echoMs.store (echoSteps[juce::jlimit (0, numEchoSteps - 1, step)]);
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

    fx2.allOff();
}

//==============================================================================
float DeckEffects::gainForDb (float db)
{
    // "Equalizador (-26 dB)" (beta5, pedido de um voluntario): como no DJM, o knob abaixa muito, mas nao zera.
    if (eqLimitado.load())
        return juce::Decibels::decibelsToGain (juce::jmax (limiteEqDb, db));

    return db <= killDb + 1.0f ? 0.0f : juce::Decibels::decibelsToGain (db);
}

bool DeckEffects::escalaLimitada() { return eqLimitado.load(); }

void DeckEffects::lerEscalaDoConfig()
{
    eqLimitado.store (Settings::eqRange() == 1 && Settings::eqActsAs() == 0);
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

    if (eqLimitado.load() && db <= limiteEqDb)
        return "-26";

    if (db <= killDb + 1.0f)
        return tr (Txt::EqCut);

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
        return tr (Txt::FilterCentre);

    return tr (v < 0 ? Txt::FilterLeft : Txt::FilterRight, juce::roundToInt (std::abs (v) * 100.0f));
}

//==============================================================================
void DeckEffects::startTail()
{
    // Config: 0 = normal (como no VirtualDJ), 1 = leve, 2 = sem eco (o backspin e a freada puros).
    const int level = Settings::stopEffectEcho();

    if (level >= 2)
        return;

    tailFeedback.store (level == 1 ? 0.40f : 0.62f);
    tailSend.store (true);
}

double DeckEffects::startBackspin (double tempoRatio)
{
    backspinRequested.store (true);
    startTail();        // o eco pega o vinil voltando e continua depois (como no VirtualDJ)

    // Distancia percorrida para tras: a velocidade cai em linha reta do pico ate zero.
    return spinPeakSpeed * backspinSeconds * 0.5 * juce::jmax (0.1, tempoRatio);
}

//==============================================================================
void DeckEffects::processFilterFade (juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    if (fadeCancel.exchange (false))
    {
        // Saindo do silencio do fim do fade: o deck acabou de parar e o leitor ainda entrega um
        // ultimo bloco da musica, sem filtro e com volume cheio, sumindo. Era o "artefato" na caida
        // do Ctrl/Alt+9. Esses blocos saem mudos.
        // E o que estava guardado no eco e no reverb (a musica de antes do fade) tambem nao volta.
        if (fadeCancelSilent.exchange (false))
        {
            // Com Key Lock, o SoundTouch ainda guarda uns 100 a 200 ms da musica: mudo por 0,4 s.
            fadeMuteBlocks = juce::jmax (3, (int) (0.4 * sampleRate / juce::jmax (1, n)));
            resetState();
        }

        fadeActive.store (false);
        fadeDone.store (false);
        fadeRequested.store (false);
    }

    if (fadeRequested.exchange (false))
    {
        fadeProgress = 0.0;
        fadeGain = 1.0f;
        fadeMuteBlocks = 0;
        runningStyle = fadeStyle.load();
        fadeDone.store (false);
        fadeActive.store (true);

        for (auto& f : fadeFilter)
            f.reset();

        transLine.clear();
        transWrite = 0;

        for (int ch = 0; ch < 2; ++ch)
        {
            transHP[ch].reset();
            transLP[ch].reset();
            loopHP[ch].reset();
            dubLow[ch] = dubHigh[ch] = 0.0f;
        }
    }

    if (fadeMuteBlocks > 0 && ! fadeActive.load())
    {
        for (int ch = 0; ch < channels; ++ch)
            buffer.clear (ch, start, n);

        // No fim do silencio, esquece o que o eco e o reverb guardaram nesse meio tempo.
        if (--fadeMuteBlocks == 0)
            resetState();

        return;
    }

    if (! fadeActive.load())
        return;

    if (fadeDone.load())
    {
        for (int ch = 0; ch < channels; ++ch)
            buffer.clear (ch, start, n);
        return;
    }

    // 8 batidas no andamento atual (sem BPM: 4 segundos). O corte sobe de 20 Hz a 6 kHz; nas duas
    // ultimas batidas o volume tambem desce ate o silencio.
    const double beat = beatSeconds.load();
    const double total = (beat > 0.0 ? beat * filterFadeBeats : 4.0) * sampleRate;
    const double progressAtStart = fadeProgress;
    fadeProgress = juce::jmin (1.0, fadeProgress + (double) n / total);

    if (runningStyle != fadeFilter0)
    {
        processTransition (buffer, start, n, channels, progressAtStart);

        if (fadeProgress >= 1.0)
            fadeDone.store (true);

        return;
    }

    const double cutoff = 20.0 * std::pow (6000.0 / 20.0, fadeProgress);
    const auto coeffs = juce::IIRCoefficients::makeHighPass (sampleRate, cutoff, 1.1);

    for (int ch = 0; ch < channels; ++ch)
    {
        fadeFilter[ch].setCoefficients (coeffs);
        fadeFilter[ch].processSamples (buffer.getWritePointer (ch, start), n);
    }

    const float target = (float) juce::jlimit (0.0, 1.0, (1.0 - fadeProgress) / 0.25);
    buffer.applyGainRamp (start, n, fadeGain, target);
    fadeGain = target;

    if (fadeProgress >= 1.0)
        fadeDone.store (true);
}

juce::String DeckEffects::nameOf (Transition t)
{
    switch (t)
    {
        case fadeFilter0: return tr (Txt::FilterFadeName);
        case fadeToGrey:  return "FadeToGrey";
        case washOut:     return "Wash Out";
        case transDelay:  return "TransDelay";
        case dubDelay:    return "Dub Delay";
        case numTransitions: break;
    }

    return {};
}

/*  As quatro transicoes do DJUCED (manual da Inpulse 300 e do DJUCED), em 8 batidas:
    - batidas 0 a 2: a musica inteira, com o efeito crescendo por baixo;
    - batidas 2 a 4: a musica some e fica o efeito;
    - batidas 4 a 8: o efeito vai acabando; nas 2 ultimas o volume desce ate o silencio.
    TransDelay: eco de 3/16 de batida, a realimentacao sobe ate 85% (manual: "no maximo, transicao facil").
    Dub Delay: eco de fita de 3/8 de batida (dub jamaicano), repeticoes mais escuras e saturadas.
    Wash Out: eco de 1 batida (um loop de 1 batida gravado) com um filtro que tira o grave cada vez mais.
    FadeToGrey: a musica "perde a cor": o grave e o agudo somem ate sobrar um meio fino, com um eco leve. */
void DeckEffects::processTransition (juce::AudioBuffer<float>& buffer, int start, int n, int channels, double p0)
{
    const double beat = beatSeconds.load() > 0.0 ? beatSeconds.load() : 0.5;
    const int maxDelay = transLine.getNumSamples() - 1;

    if (maxDelay < 2)
        return;

    double beatsOfDelay = 0.5, fb0 = 0.5, fb1 = 0.5;

    switch (runningStyle)
    {
        case transDelay: beatsOfDelay = 3.0 / 16.0; fb0 = 0.50; fb1 = 0.85; break;
        case dubDelay:   beatsOfDelay = 3.0 / 8.0;  fb0 = 0.70; fb1 = 0.86; break;
        case washOut:    beatsOfDelay = 1.0;        fb0 = 0.60; fb1 = 0.90; break;
        default:         beatsOfDelay = 0.5;        fb0 = 0.50; fb1 = 0.75; break;     // FadeToGrey
    }

    const int delay = juce::jlimit (1, maxDelay, (int) std::round (beatsOfDelay * beat * sampleRate));
    const double p1 = fadeProgress;
    const double pm = 0.5 * (p0 + p1);

    // Filtros que andam com o progresso (um valor por bloco basta: o bloco e curto).
    if (runningStyle == washOut)
    {
        const auto c = juce::IIRCoefficients::makeHighPass (sampleRate, 150.0 * std::pow (2500.0 / 150.0, juce::jmin (1.0, pm / 0.6)), 0.8);
        for (int ch = 0; ch < 2; ++ch)
            loopHP[ch].setCoefficients (c);
    }
    else if (runningStyle == fadeToGrey)
    {
        const double q = juce::jmin (1.0, pm / 0.6);
        const auto hp = juce::IIRCoefficients::makeHighPass (sampleRate, 20.0 * std::pow (400.0 / 20.0, q), 0.7);
        const auto lp = juce::IIRCoefficients::makeLowPass (sampleRate, 18000.0 * std::pow (3000.0 / 18000.0, q), 0.7);
        for (int ch = 0; ch < 2; ++ch)
        {
            transHP[ch].setCoefficients (hp);
            transLP[ch].setCoefficients (lp);
        }
    }

    const float kLow = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 2500.0f / (float) sampleRate);
    const float kHigh = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 250.0f / (float) sampleRate);
    int w = transWrite % (maxDelay + 1);

    for (int i = 0; i < n; ++i)
    {
        const double p = p0 + (p1 - p0) * (double) i / (double) juce::jmax (1, n);
        const float dry = (float) juce::jlimit (0.0, 1.0, (0.5 - p) / 0.25);          // inteira ate 1/4, some ate 1/2
        const float end = (float) juce::jlimit (0.0, 1.0, (1.0 - p) / 0.25);          // silencio no fim
        const float fb = (float) (fb0 + (fb1 - fb0) * juce::jmin (1.0, p / 0.5));
        const float send = (float) juce::jlimit (0.0, 1.0, (0.55 - p) / 0.3);         // o efeito so recebe a musica
        int r = w - delay;
        if (r < 0)
            r += maxDelay + 1;

        for (int ch = 0; ch < channels; ++ch)
        {
            const int c = juce::jmin (ch, 1);
            float x = buffer.getSample (ch, start + i);

            if (runningStyle == fadeToGrey)
                x = transLP[c].processSingleSampleRaw (transHP[c].processSingleSampleRaw (x));

            auto* line = transLine.getWritePointer (c);
            float back = line[r];

            if (runningStyle == dubDelay)
            {
                // Fita: as repeticoes perdem agudo e grave e saturam um pouco.
                dubLow[c] += (back - dubLow[c]) * kLow;
                dubHigh[c] += (dubLow[c] - dubHigh[c]) * kHigh;
                back = std::tanh (1.2f * (dubLow[c] - dubHigh[c])) / 1.2f;
            }
            else if (runningStyle == washOut)
            {
                back = loopHP[c].processSingleSampleRaw (back);
            }

            line[w] = x * send + back * fb;
            const float wet = back * (runningStyle == fadeToGrey ? 0.7f : 0.8f);
            buffer.setSample (ch, start + i, (x * dry + wet) * end);
        }

        if (++w > maxDelay)
            w = 0;
    }

    transWrite = w;
}

void DeckEffects::resetState()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        lowPass[ch].reset();
        highPassFilter[ch].reset();
        sweepFilter[ch].reset();

        for (auto* f : { &lowLP[ch], &lowHP[ch], &highLP[ch], &highHP[ch], &alignLP[ch], &alignHP[ch] })
        {
            f->a.reset();
            f->b.reset();
        }

        spinSmooth[ch] = 0.0f;
    }

    delayBuffer.clear();
    transLine.clear();
    history.clear();
    reverbFx.reset();
    flangerFx.reset();
    phaserFx.reset();
}

void DeckEffects::prepareToPlay (int samplesPerBlockExpected, double newSampleRate)
{
    source.prepareToPlay (samplesPerBlockExpected, newSampleRate);
    sampleRate = newSampleRate;

    for (int ch = 0; ch < 2; ++ch)
    {
        lowPass[ch].reset();
        highPassFilter[ch].reset();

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

    // Linha de atraso com espaco para ate 2,5 segundos (2 batidas a 50 BPM); o tempo do Eco muda pelo Beat FX.
    delayBuffer.setSize (2, (int) (2.5 * sampleRate) + 1);
    transLine.setSize (2, (int) (2.5 * sampleRate) + 1);
    transLine.clear();
    transWrite = 0;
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

    fx2.prepare (sampleRate);

    // Flanger: atraso curto (de ~1 a ~7 ms) que vai e volta devagar, com muita realimentacao:
    // o "aviao passando", bem marcado.
    maxFxBlock = juce::jmax (samplesPerBlockExpected, 512) * 2;
    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxFxBlock, 2 };
    flangerFx.prepare (spec);
    flangerFx.setRate (0.3f);       // uma varredura a cada 3,3 s (eram 8,3: nao dava tempo de ouvir)
    flangerFx.setDepth (1.0f);      // a varredura inteira: 0,15 ms ate 6 ms
    // Realimentacao alta: e dela que vem o brilho metalico e o movimento do flanger. O pico fica em
    // umas 2,2 vezes o da musica, que e normal num pente - por isso o teto de pico do
    // processModulation e mais largo para este efeito e para o phaser.
    flangerFx.setFeedback (0.75f);
    flangerFx.setMix (flangerMixFor (depth[flanger].load()));     // a mistura segue a intensidade (knob)

    // Phaser: varre de ~100 Hz a ~8 kHz com ressonancia alta: o som "gira", diferente do flanger.
    phaserFx.prepare (spec);
    // A forca de antes (com 0,55 de ressonancia ficou leve demais); o volume agora e igualado sozinho.
    // O phaser do JUCE varre em escala logaritmica entre 20 Hz e 20 kHz, e corta o que passar de
    // 1,0 nessa escala. Com centro em 900 Hz e profundidade 1,0 a varredura pedia de 0,05 a 1,05:
    // ia de 28 Hz a 20 kHz e CONGELAVA no teto em cada ciclo. Agora centro e profundidade estao
    // calculados para varrer exatamente de 200 Hz a 2 kHz, que e onde o ouvido le o phasing, sem
    // nunca encostar nos limites.
    phaserFx.setRate (0.3f);
    phaserFx.setDepth (0.33f);
    phaserFx.setCentreFrequency (632.0f);
    phaserFx.setFeedback (phaserFeedbackFor (depth[phaser].load()));     // a ressonancia segue a intensidade (knob)
    phaserFx.setMix (0.5f);

    // Rampas para ligar, desligar e mudar o EQ sem estalos.
    for (auto* s : { &echoSend, &reverbSend, &flangerMix, &phaserMix })
        s->reset (sampleRate, 0.03);

    lpAmount = isOn (filter) ? depth[filter].load() : 0.0f;
    hpAmount = isOn (highPass) ? depth[highPass].load() : 0.0f;
    flangerMix.setCurrentAndTargetValue (isOn (flanger) ? 1.0f : 0.0f);
    phaserMix.setCurrentAndTargetValue (isOn (phaser) ? 1.0f : 0.0f);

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
    // Stems tocando (beta6): o agudo e o grave mexem na voz e no instrumental, nao no som.
    const bool plano = eqPlanoPelosStems.load();

    for (int b = 0; b < numBands; ++b)
        eqGain[b].setTargetValue (plano ? 1.0f : gainForDb (eqDb[b].load()));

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
    {
        backspinActive.store (false);
        tailSend.store (false);             // o giro acabou: o eco so continua soando, sumindo aos poucos
        tailBoostLeft = (int) (4.0 * sampleRate);
    }
}

//==============================================================================
void DeckEffects::processSweptFilter (juce::IIRFilter* filters, float& amount, Effect which, bool lowPassType,
                                      juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    const float target = isOn (which) ? depth[which].load() : 0.0f;

    if (amount <= 0.0f && target <= 0.0f)
    {
        for (int ch = 0; ch < 2; ++ch)
            filters[ch].reset();

        return;
    }

    // Anda ate o alvo em filterSweepSeconds (do aberto ao ponto do efeito), em pedacos de 32 amostras.
    const float stepPerSample = 1.0f / (float) (filterSweepSeconds * sampleRate);
    constexpr int chunk = 32;

    for (int pos = 0; pos < n; pos += chunk)
    {
        const int len = juce::jmin (chunk, n - pos);
        const float move = stepPerSample * (float) len;
        amount = amount < target ? juce::jmin (target, amount + move) : juce::jmax (target, amount - move);

        // Curva exponencial, como o ouvido percebe: LP de 20 kHz ate 400 Hz; HP de 20 Hz ate 1,5 kHz.
        const double a = (double) amount;
        const auto coeffs = lowPassType
            ? juce::IIRCoefficients::makeLowPass  (sampleRate, juce::jmin (0.45 * sampleRate, 20000.0 * std::pow (filterCutoffHz / 20000.0, a)), filterQ)
            : juce::IIRCoefficients::makeHighPass (sampleRate, 20.0 * std::pow (highPassHz / 20.0, a), filterQ);

        for (int ch = 0; ch < channels; ++ch)
        {
            filters[ch].setCoefficients (coeffs);
            filters[ch].processSamples (buffer.getWritePointer (ch, start + pos), len);
        }
    }
}

void DeckEffects::processLoopOut (juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    // Ligado: desce ate o silencio no tempo pedido. Desligado: volta ao volume cheio em 30 ms.
    const bool on = isOn (loopOut);

    if (! on && loopOutGain >= 1.0f)
    {
        loopOutSilent.store (false);
        return;
    }

    const float down = 1.0f / (float) juce::jmax (1.0, loopOutSeconds.load() * sampleRate);
    const float up = 1.0f / (float) (0.03 * sampleRate);

    for (int i = 0; i < n; ++i)
    {
        loopOutGain = on ? juce::jmax (0.0f, loopOutGain - down) : juce::jmin (1.0f, loopOutGain + up);

        // Volume descendo em linha reta: mais suave no comeco que a curva de antes (ao quadrado).
        const float g = loopOutGain;

        for (int ch = 0; ch < channels; ++ch)
            buffer.getWritePointer (ch, start)[i] *= g;
    }

    loopOutSilent.store (on && loopOutGain <= 0.0f);
}

void CafFlanger::prepare (const juce::dsp::ProcessSpec& spec)
{
    taxa = spec.sampleRate > 0.0 ? spec.sampleRate : 44100.0;

    // Espaco para o atraso maximo e mais uma folga para a interpolacao.
    const int tamanho = (int) (taxa * (maxMs + 4.0f) * 0.001) + 8;

    for (auto& l : linha)
    {
        l.resize (tamanho);
        l.fill (0.0f);
    }

    reset();
}

void CafFlanger::reset()
{
    for (auto& l : linha)
        l.fill (0.0f);

    escrita[0] = escrita[1] = 0;
    fase = 0.0f;
}

float CafFlanger::delayMsAt (float lfoPhase) const
{
    // Triangulo: sobe na primeira metade do ciclo, desce na segunda. Mais parelho que o seno, que
    // passa correndo pelo meio e se demora nos extremos.
    const float t = lfoPhase < 0.5f ? lfoPhase * 2.0f : (1.0f - lfoPhase) * 2.0f;

    // Varredura em escala logaritmica: de 0,15 ms ate 6 ms. Em frequencia, os pentes do flanger se
    // afastam assim, entao o movimento soa parelho do grave ao agudo.
    return minMs * std::pow (maxMs / minMs, t * depth);
}

float CafFlanger::leInterpolado (int canal, float atraso) const
{
    const auto& l = linha[canal];
    const int tamanho = l.size();

    if (tamanho == 0)
        return 0.0f;

    const float pos = (float) escrita[canal] - atraso;
    int i0 = (int) std::floor (pos);
    const float frac = pos - (float) i0;

    i0 = ((i0 % tamanho) + tamanho) % tamanho;
    const int i1 = (i0 + 1) % tamanho;

    return l.getUnchecked (i0) * (1.0f - frac) + l.getUnchecked (i1) * frac;
}

void CafFlanger::escreve (int canal, float v)
{
    auto& l = linha[canal];
    const int tamanho = l.size();

    if (tamanho == 0)
        return;

    escrita[canal] = (escrita[canal] + 1) % tamanho;
    l.set (escrita[canal], std::isfinite (v) ? juce::jlimit (-4.0f, 4.0f, v) : 0.0f);
}

template <typename Fx>
void DeckEffects::processModulation (Fx& fx, juce::SmoothedValue<float>& mix, Effect which, float level,
                                     juce::AudioBuffer<float>& buffer, int start, int n, int channels)
{
    // Ligado e o efeito inteiro: a intensidade (knob) e a forca do proprio efeito, acertada antes.
    mix.setTargetValue (isOn (which) ? 1.0f : 0.0f);

    if (! mix.isSmoothing() && mix.getTargetValue() <= 0.0f)
    {
        // Desligado: nada a fazer. Ao ligar de novo, comeca do zero (sem resto do som antigo).
        if (mix.getCurrentValue() <= 0.0f && wasModulating[which])
        {
            fx.reset();
            wasModulating[which] = false;
            modulationGain[which] = 1.0f;
            lastModulationGain[which] = 1.0f;
        }

        return;
    }

    wasModulating[which] = true;

    for (int ch = 0; ch < 2; ++ch)
        scratch.copyFrom (ch, 0, buffer, juce::jmin (ch, channels - 1), start, n);

    juce::dsp::AudioBlock<float> block (scratch.getArrayOfWritePointers(), 2, 0, (size_t) n);

    for (int done = 0; done < n; done += maxFxBlock)
    {
        auto part = block.getSubBlock ((size_t) done, (size_t) juce::jmin (maxFxBlock, n - done));
        fx.process (juce::dsp::ProcessContextReplacing<float> (part));
    }

    // Mesmo volume da musica: compara a energia do som original com a do som com efeito e acerta
    // o ganho devagar (~150 ms), para nao "bombear". Limitado entre -6 e +8 dB.
    {
        double dry = 0.0, wet = 0.0;
        float dryPeak = 0.0f, wetPeak = 0.0f;

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto* d = buffer.getReadPointer (juce::jmin (ch, channels - 1), start);
            const auto* w = scratch.getReadPointer (ch);

            for (int i = 0; i < n; ++i)
            {
                dry += (double) d[i] * d[i];
                wet += (double) w[i] * w[i];
                dryPeak = juce::jmax (dryPeak, std::abs (d[i]));
                wetPeak = juce::jmax (wetPeak, std::abs (w[i]));
            }
        }

        if (dry > 1.0e-7 * n && wet > 1.0e-9 * n)
        {
            const float target = juce::jlimit (0.25f, 2.5f, (float) std::sqrt (dry / wet));
            const float alpha = 1.0f - std::exp (-(float) n / (0.15f * (float) sampleRate));
            modulationGain[which] += (target - modulationGain[which]) * alpha;

            // Ressonancia (uma nota que bate com o efeito): o pico nao passa muito o da musica, na hora.
            //
            // O flanger e o phaser tem teto mais alto, e isso e de proposito. Os dois sao pentes, e
            // pente E feito de picos: apertar o pico deles e apertar o proprio efeito. Com o teto
            // de 1,25 o flanger precisava de tao pouca realimentacao que caia em 0,45 dB de
            // movimento - exatamente o "leve demais" que o DJ ja tinha reclamado uma vez, e que
            // este teste existe para impedir. Quem cuida do volume nos dois e a comparacao de
            // energia acima, que e o que o ouvido chama de volume. Para eco e reverb o teto
            // apertado continua: ali um pico alto e ressonancia indesejada, nao o efeito.
            const float tetoDePico = (which == flanger || which == phaser) ? 2.5f : 1.25f;

            if (wetPeak * modulationGain[which] > tetoDePico * dryPeak)
                modulationGain[which] = tetoDePico * dryPeak / wetPeak;
        }
    }

    // O ganho muda em rampa dentro do bloco (sem degrau, sem estalo).
    const float gain = modulationGain[which] * level;
    const float from = lastModulationGain[which] * level;
    lastModulationGain[which] = modulationGain[which];

    for (int i = 0; i < n; ++i)
    {
        const float m = mix.getNextValue();
        const float g = from + (gain - from) * (float) (i + 1) / (float) n;

        for (int ch = 0; ch < channels; ++ch)
        {
            auto* out = buffer.getWritePointer (ch, start);
            out[i] = out[i] * (1.0f - m) + scratch.getSample (ch, i) * m * g;
        }
    }
}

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

    // Tempo do Eco mudou (Beat FX, BEAT esquerda/direita), ou o andamento da musica mudou.
    {
        const double beat = beatSeconds.load();
        const double seconds = beat > 0.0 ? beat * echoBeats[juce::jlimit (0, numEchoBeats - 1, echoBeatIndex.load())]
                                          : echoMs.load() / 1000.0;
        const int wanted = juce::jlimit (1, delayBuffer.getNumSamples() - 1, (int) (seconds * sampleRate));

        if (wanted != delaySamples)
        {
            delaySamples = wanted;
            delayWrite = delayWrite % delaySamples;
        }
    }
    echoSend.setTargetValue (isOn (echo) || tailSend.load() ? 1.0f : 0.0f);

    if (tailBoostRequested.exchange (false))
        tailBoostLeft = (int) (4.0 * sampleRate);   // depois da freada/backspin: o rastro dura mais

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

    // --- Filtro LP e Filtro HP (o corte anda devagar, como o knob) ---
    processSweptFilter (lowPass, lpAmount, filter, true, buffer, start, n, channels);
    processSweptFilter (highPassFilter, hpAmount, highPass, false, buffer, start, n, channels);

    // --- Flanger e Phaser ---
    // A realimentacao alta deixa o som mais forte em algumas notas: o nivel compensa.
    flangerFx.setMix (flangerMixFor (depth[flanger].load()));
    phaserFx.setFeedback (phaserFeedbackFor (depth[phaser].load()));
    processModulation (flangerFx, flangerMix, flanger, flangerLevel, buffer, start, n, channels);
    processModulation (phaserFx,  phaserMix,  phaser,  phaserLevel,  buffer, start, n, channels);

    // --- PAD FX2 (antes do Eco e do Reverb: o rastro deles leva o efeito junto) ---
    {
        // O relogio diz onde a agulha esta (depois deste bloco): volta o tamanho do bloco.
        const double beat = beatSeconds.load();
        double beatsAtStart = std::numeric_limits<double>::quiet_NaN();

        if (beatClock && beat > 0.0 && fx2.isOn (PadFx2::beatgrid))
            beatsAtStart = beatClock() - (n / sampleRate) / beat;

        fx2.process (buffer, start, n, channels, beat, beatsAtStart);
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
                line[w] = out[i] * send + delayed * (tailSend.load (std::memory_order_relaxed) || tailBoostLeft > 0 ? tailFeedback.load (std::memory_order_relaxed) : echoFeedback);
                out[i] += delayed * echoLevel * depth[echo].load (std::memory_order_relaxed);
            }

            if (++w >= delaySamples)
                w = 0;

            if (tailBoostLeft > 0)
                --tailBoostLeft;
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

    // --- Loop Out (por ultimo: o fade leva junto o eco e o reverb) ---
    processLoopOut (buffer, start, n, channels);
    processFilterFade (buffer, start, n, channels);
}
}
