#pragma once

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
}
