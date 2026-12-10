#include "AvisoSemSom.h"
#include "Lang.h"

namespace cafdj
{
namespace
{
    constexpr float zerado = 0.02f;         // fader ou knob praticamente no zero
    constexpr float inaudivel = 0.05f;      // volume vezes crossfader: o mesmo limite do "no ar" do Sync
}

juce::String AvisoSemSom::verificar (const Deck& a, const Deck& b, float master, bool autoCaf, double agora)
{
    const Deck* decks[2] = { &a, &b };

    auto chegaNasCaixas = [master] (const Deck& d)
    {
        return d.tocando && d.volume * d.crossfader > inaudivel && master > zerado;
    };

    if (autoCaf || chegaNasCaixas (a) || chegaNasCaixas (b))
    {
        esquece (0);
        esquece (1);
        return {};
    }

    for (int d = 0; d < 2; ++d)
    {
        const auto& deck = *decks[d];

        if (! deck.tocando || deck.fone)
        {
            esquece (d);
            continue;
        }

        if (desde[d] < 0.0)
            desde[d] = agora;

        if (avisado[d] || agora - desde[d] < espera)
            continue;

        avisado[d] = true;
        const juce::String letra = d == 0 ? "A" : "B";

        if (master <= zerado)
            return tr (Txt::AvisoSemSomMaster, letra);

        if (deck.crossfader <= deck.volume)
            return tr (Txt::AvisoSemSomCrossfader, letra, d == 0 ? "B" : "A");

        return tr (Txt::AvisoSemSomVolume, letra);
    }

    return {};
}

bool AvisoSemSom::placaDoVoicemeeter (const juce::String& nome)
{
    return nome.containsIgnoreCase ("voicemeeter");
}
}
