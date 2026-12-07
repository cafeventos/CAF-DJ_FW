#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <algorithm>

namespace cafdj::SmartFader
{
    /** O BPM da faixa que entra comparado com o da que sai: 1, ou 2 / 0,5 (128 com 64). */
    inline double scaleFor (double fromBpm, double toBpm)
    {
        double scale = 1.0;

        for (double f : { 2.0, 0.5 })
            if (std::abs (std::log (toBpm * f / fromBpm)) < std::abs (std::log (toBpm * scale / fromBpm)))
                scale = f;

        return scale;
    }

    /** Tempo (em %, de -8 a +8) de cada deck num ponto da passagem.
        p: 0 = comecou (so a que sai no ar), 1 = acabou (so a que entra).
        fromBpm, toBpm: BPM atual de cada faixa quando a passagem comecou.
        fromBase, toBase: BPM original de cada faixa (sem o ajuste de tempo). */
    inline void tempos (double fromBpm, double toBpm, double scale, double p,
                        double fromBase, double toBase, double& fromPercent, double& toPercent)
    {
        p = std::clamp (p, 0.0, 1.0);
        const double target = fromBpm + (toBpm * scale - fromBpm) * p;
        auto pct = [] (double bpm, double base) { return std::clamp ((bpm / base - 1.0) * 100.0, -8.0, 8.0); };
        fromPercent = pct (target, fromBase);
        toPercent = pct (target / scale, toBase);
    }

    /** Uma passagem do Smart Fader (0.77-beta1). Decisao do DJ, 07/12, depois do erro da beta2 (os BPMs da
        passagem da manha, 133 e 132, guardados ate a tarde, levaram faixas de 128 e 127 para 133): o Smart
        Fader nao guarda nada entre uma passagem e outra. Os BPMs sao lidos no instante em que o crossfader
        sai de uma ponta, e valem so ate ele chegar a uma ponta. Faixa nova ou grid mexido em qualquer deck
        no meio da passagem cancela a passagem (o andamento fica onde esta); o crossfader no meio, sem ter
        saido de uma ponta (Smart Fader ligado ou faixa trocada com ele no meio), nao faz nada. */
    class Passage
    {
    public:
        struct Deck
        {
            juce::String file;          // faixa carregada ("" = vazio)
            double gridBpm = 0.0;       // BPM do grid da faixa, sem o ajuste de tempo (0 = desconhecido)
            double currentBpm = 0.0;    // BPM tocando agora (grid x tempo)
            bool ready() const          { return file.isNotEmpty() && gridBpm > 0.0; }
        };

        enum class Result { nothing, started, apply, finished, cancelled };

        static bool atEnd (double t)    { return t <= 0.02 || t >= 0.98; }

        /** Smart Fader ligado (ou desligado): esquece tudo. */
        void reset (double t)
        {
            running = false;
            leftEnd = atEnd (t);
            from = t < 0.5 ? 0 : 1;
        }

        /** O crossfader foi para t (0 = so o A, 1 = so o B). Em started, apply e finished, pctA e pctB
            trazem o tempo (em %) a aplicar em cada deck. */
        Result follow (double t, const Deck& a, const Deck& b, double& pctA, double& pctB)
        {
            const Deck* d[2] = { &a, &b };

            if (running)
            {
                for (int i = 0; i < 2; ++i)
                    if (d[i]->file != files[i] || std::abs (d[i]->gridBpm - grids[i]) > 1.0e-6)
                    {
                        running = false;
                        leftEnd = atEnd (t);
                        from = t < 0.5 ? 0 : 1;
                        return Result::cancelled;
                    }

                tempos (t, a, b, pctA, pctB);

                if (atEnd (t))
                {
                    running = false;
                    leftEnd = true;
                    from = t < 0.5 ? 0 : 1;
                    return Result::finished;
                }

                return Result::apply;
            }

            if (atEnd (t))
            {
                leftEnd = true;
                from = t < 0.5 ? 0 : 1;
                return Result::nothing;
            }

            if (! leftEnd)
                return Result::nothing;

            leftEnd = false;

            if (! a.ready() || ! b.ready())
                return Result::nothing;

            // Saiu da ponta agora: le os BPMs deste instante.
            const Deck& on  = from == 0 ? a : b;
            const Deck& off = from == 0 ? b : a;
            fromBpm = on.currentBpm;
            toBpm = off.currentBpm;
            scale = scaleFor (fromBpm, toBpm);

            for (int i = 0; i < 2; ++i)
            {
                files[i] = d[i]->file;
                grids[i] = d[i]->gridBpm;
            }

            running = true;
            tempos (t, a, b, pctA, pctB);
            return Result::started;
        }

        bool isRunning() const          { return running; }
        int fromDeck() const            { return from; }
        double startBpm() const         { return fromBpm; }
        double endBpm() const           { return toBpm * scale; }

    private:
        void tempos (double t, const Deck& a, const Deck& b, double& pctA, double& pctB) const
        {
            double fromPct = 0.0, toPct = 0.0;
            const Deck& on  = from == 0 ? a : b;
            const Deck& off = from == 0 ? b : a;
            SmartFader::tempos (fromBpm, toBpm, scale, from == 0 ? t : 1.0 - t, on.gridBpm, off.gridBpm, fromPct, toPct);
            pctA = from == 0 ? fromPct : toPct;
            pctB = from == 0 ? toPct : fromPct;
        }

        bool running = false, leftEnd = false;
        int from = 0;
        double fromBpm = 0.0, toBpm = 0.0, scale = 1.0;
        juce::String files[2];
        double grids[2] { 0.0, 0.0 };
    };
}

