#include "AutoCaf.h"
#include "Speech.h"

namespace cafdj
{
AutoCaf::AutoCaf (DeckPanel& deckA, DeckPanel& deckB, DeckEngine& engineA, DeckEngine& engineB, MixerPanel& m)
    : a (deckA), b (deckB), ea (engineA), eb (engineB), mixer (m)
{
}

void AutoCaf::announceTrack (int index)
{
    if (! juce::isPositiveAndBelow (index, playlist.size()))
        return;

    announce (T ("Auto-CAF, faixa ") + juce::String (index + 1) + T (" de ") + juce::String (playlist.size())
              + ": " + playlist[index].getFileNameWithoutExtension(), false);
}

void AutoCaf::start()
{
    if (running)
        return;

    if (playlist.isEmpty())
    {
        announce (T ("A lista do Auto-CAF está vazia."));
        return;
    }

    // Comeca no deck que estiver livre (de preferencia o A).
    const int target = ! ea.isPlaying() ? 0 : (! eb.isPlaying() ? 1 : -1);

    if (target < 0)
    {
        announce (T ("Os dois decks estão tocando. Pause um deles para o Auto-CAF começar."));
        return;
    }

    // Procura a primeira faixa que abre de verdade.
    int first = 0;

    while (first < playlist.size() && ! panel (target).loadFile (playlist[first]))
        ++first;

    if (first >= playlist.size())
    {
        announce (T ("Nenhuma faixa da lista pôde ser aberta."));
        return;
    }

    running = true;
    fading = false;
    a.automixing = b.automixing = true;

    const int other = 1 - target;

    if (engine (other).isPlaying())
    {
        // Ja tem musica tocando no outro deck: entra com uma transicao, como um DJ faria.
        active = other;
        current = -1;
        preloaded = first;
        panel (target).autoPlay();
        fading = true;
        fadeFrom = mixer.getCrossfader();
        fadeStartMs = juce::Time::getMillisecondCounterHiRes();
    }
    else
    {
        active = target;
        current = first;
        preloaded = -1;
        mixer.setCrossfaderSilently (sideOf (target));
        panel (target).autoPlay();
        prepareNext();
    }

    announceTrack (first);
}

void AutoCaf::stop (bool speak)
{
    running = false;
    fading = false;
    preloaded = -1;
    a.automixing = b.automixing = false;

    if (speak)
        announce (T ("Auto-CAF parado. A música continua: os decks são seus."));
}

bool AutoCaf::prepareNext()
{
    const int other = 1 - active;

    if (engine (other).isPlaying())
        return false;

    for (int next = current + 1; next < playlist.size(); ++next)
    {
        if (panel (other).loadFile (playlist[next]))
        {
            preloaded = next;
            return true;
        }
    }

    preloaded = -1;
    return false;
}

void AutoCaf::finishFade()
{
    fading = false;

    const int old = active;
    panel (old).autoStop();

    active = 1 - old;
    current = preloaded;
    preloaded = -1;

    prepareNext();
}

void AutoCaf::update()
{
    if (! running)
        return;

    const double now = juce::Time::getMillisecondCounterHiRes();

    if (fading)
    {
        const double t = juce::jlimit (0.0, 1.0, (now - fadeStartMs) / (fadeSeconds * 1000.0));
        const double target = sideOf (1 - active);
        mixer.setCrossfaderSilently (fadeFrom + (target - fadeFrom) * t);

        if (t >= 1.0)
            finishFade();

        return;
    }

    auto& e = engine (active);

    // A lista pode ter crescido depois do inicio: carrega a proxima assim que der.
    if (preloaded < 0 && current + 1 < playlist.size())
        prepareNext();

    const bool nearEnd = e.isLoaded() && (e.getRemaining() <= fadeSeconds || (! e.isPlaying() && e.hasFinished()));

    if (preloaded >= 0 && nearEnd)
    {
        // Hora da transicao: solta a proxima e leva o crossfader para o outro lado.
        panel (1 - active).autoPlay();
        fading = true;
        fadeFrom = mixer.getCrossfader();
        fadeStartMs = now;
        announceTrack (preloaded);
        return;
    }

    if (preloaded < 0 && current + 1 >= playlist.size() && ! e.isPlaying() && e.hasFinished())
    {
        stop (false);
        announce (T ("Auto-CAF terminou a lista."), false);
    }
}
}
