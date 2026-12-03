#include "StemsDeck.h"
#include "AudioFormats.h"
#include "Settings.h"

namespace cafdj::Stems
{
std::atomic<bool>& modoStems()          { static std::atomic<bool> v { false }; return v; }
std::atomic<float>& extrairTirar()      { static std::atomic<float> v { 0.0f }; return v; }
std::atomic<float>& extrairIsolar()     { static std::atomic<float> v { 0.0f }; return v; }

void lerDoConfig()
{
    modoStems() = Settings::eqActsAs() == 1;
    extrairTirar() = (float) Settings::stemsBleedRemove() / 100.0f;
    extrairIsolar() = (float) Settings::stemsBleedIsolate() / 100.0f;
}

float ganhoDoEq (float db)
{
    if (db >= 0.0f)
        return 1.0f;

    if (db <= -26.0f)
        return 0.0f;        // o corte (kill) e o fim do knob

    return 1.0f + db / 26.0f;
}

float mistura (float o, float v, float i, float gV, float gI, float eT, float eI)
{
    // O que a IA nao pos nem na voz nem no instrumental entra na medida em que as duas partes estao
    // ligadas: com as duas inteiras, a soma e exatamente a original.
    const float resto = o - v - i;
    float s = gV * v + gI * i + gV * gI * resto;

    // "Quanto extrair": puxa de volta para a original, so na parte que foi tirada.
    const float b = juce::jmax (eT * (1.0f - gV), eI * (1.0f - gI));

    if (b > 0.0f)
        s += b * (juce::jmax (gV, gI) * o - s);

    return s;
}

//==============================================================================
Estado::Estado (const std::atomic<float>& a, const std::atomic<float>& b, std::atomic<bool>& p)
    : juce::Thread ("stems-deck"), alto (a), baixo (b), plano (p)
{
}

Estado::~Estado()
{
    stopThread (5000);
}

void Estado::carregar (const juce::File& v, const juce::File& i)
{
    if (dono != nullptr || isThreadRunning())
        return;

    arqVoz = v;
    arqInstr = i;
    startThread (juce::Thread::Priority::low);
}

void Estado::run()
{
    auto d = std::make_unique<Dados>();
    juce::AudioFormatManager formatos;
    registerAudioFormats (formatos);

    auto le = [&] (const juce::File& f, std::vector<juce::int16>* destino) -> juce::int64
    {
        std::unique_ptr<juce::AudioFormatReader> r (formatos.createReaderFor (f));

        if (r == nullptr || r->lengthInSamples <= 0)
            return -1;

        const auto n = r->lengthInSamples;
        destino[0].resize ((size_t) n);
        destino[1].resize ((size_t) n);
        juce::AudioBuffer<float> bloco (2, 65536);

        for (juce::int64 pos = 0; pos < n; pos += bloco.getNumSamples())
        {
            if (threadShouldExit())
                return -1;

            const int len = (int) juce::jmin ((juce::int64) bloco.getNumSamples(), n - pos);
            r->read (&bloco, 0, len, pos, true, true);

            for (int ch = 0; ch < 2; ++ch)
            {
                auto* s = bloco.getReadPointer (ch);
                for (int k = 0; k < len; ++k)
                    destino[ch][(size_t) (pos + k)] = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (s[k] * 32767.0f));
            }
        }

        return n;
    };

    const auto nv = le (arqVoz, d->voz);
    const auto ni = nv > 0 ? le (arqInstr, d->instr) : -1;

    if (nv <= 0 || ni <= 0)
        return;

    d->n = juce::jmin (nv, ni);
    dono = std::move (d);
    dados.store (dono.get());
}

//==============================================================================
Fonte::Fonte (juce::PositionableAudioSource& e, double taxa, std::shared_ptr<Estado> st, bool p, int s)
    : entrada (e), razao (Estado::Dados::taxa / juce::jmax (1.0, taxa)), estado (std::move (st)), principal (p), saida (s)
{
}

void Fonte::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    const auto pos = entrada.getNextReadPosition();
    entrada.getNextAudioBlock (info);

    const auto* d = estado != nullptr ? estado->agora() : nullptr;

    // So a voz ou so o instrumental (beta8, para a memoria do loop): troca o som pelo stem.
    if (saida != 0)
    {
        auto& buf = *info.buffer;
        constexpr float escala = 1.0f / 32767.0f;

        if (d == nullptr)
        {
            info.clearActiveBufferRegion();
            return;
        }

        for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
        {
            float* s = buf.getWritePointer (ch, info.startSample);
            const auto& fonte = saida == 1 ? d->voz[ch] : d->instr[ch];

            for (int k = 0; k < info.numSamples; ++k)
            {
                const auto idx = razao == 1.0 ? pos + k : (juce::int64) ((double) (pos + k) * razao);
                s[k] = idx >= 0 && idx < d->n ? fonte[(size_t) idx] * escala : 0.0f;
            }
        }

        return;
    }

    const bool ativo = d != nullptr && modoStems().load();

    if (principal && estado != nullptr)
        estado->plano.store (ativo);

    if (! ativo)
    {
        gVozAntes = gInstrAntes = 1.0f;
        return;
    }

    // O EQ do momento, sem degrau: o ganho anda em linha reta ao longo do bloco.
    const float gV = ganhoDoEq (estado->alto.load()), gI = ganhoDoEq (estado->baixo.load());
    const float eT = extrairTirar().load(), eI = extrairIsolar().load();
    auto& buf = *info.buffer;
    const int n = info.numSamples;
    const int canais = juce::jmin (2, buf.getNumChannels());
    constexpr float escala = 1.0f / 32767.0f;

    for (int k = 0; k < n; ++k)
    {
        const float t = n > 1 ? (float) k / (float) (n - 1) : 1.0f;
        const float gv = gVozAntes + (gV - gVozAntes) * t;
        const float gi = gInstrAntes + (gI - gInstrAntes) * t;

        // A posicao do stem: mesma faixa, convertida da taxa da faixa para 44100 (a dos stems).
        const auto idx = razao == 1.0 ? pos + k : (juce::int64) ((double) (pos + k) * razao);

        for (int ch = 0; ch < canais; ++ch)
        {
            float* s = buf.getWritePointer (ch, info.startSample);
            float v = 0.0f, i = 0.0f;

            if (idx >= 0 && idx < d->n)
            {
                v = d->voz[ch][(size_t) idx] * escala;
                i = d->instr[ch][(size_t) idx] * escala;
            }

            s[k] = mistura (s[k], v, i, gv, gi, eT, eI);
        }
    }

    gVozAntes = gV;
    gInstrAntes = gI;
}
}
