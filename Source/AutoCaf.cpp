#include "AutoCaf.h"
#include "Settings.h"
#include "Speech.h"

namespace cafdj
{
//==============================================================================
TrackDurations::TrackDurations()
    : juce::Thread ("CAF-DJ duracao das faixas")
{
    formats.registerBasicFormats();
}

TrackDurations::~TrackDurations()
{
    stopThread (3000);
}

void TrackDurations::request (const juce::Array<juce::File>& files)
{
    {
        const juce::ScopedLock sl (lock);

        for (auto& f : files)
            if (known.find (f.getFullPathName()) == known.end() && ! pending.contains (f))
                pending.add (f);
    }

    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    else
        notify();
}

bool TrackDurations::get (const juce::File& file, double& seconds) const
{
    const juce::ScopedLock sl (lock);
    auto it = known.find (file.getFullPathName());

    if (it == known.end())
        return false;

    seconds = it->second;
    return true;
}

void TrackDurations::run()
{
    while (! threadShouldExit())
    {
        juce::File next;
        {
            const juce::ScopedLock sl (lock);

            if (! pending.isEmpty())
                next = pending.removeAndReturn (0);
        }

        if (next == juce::File())
        {
            wait (-1);
            continue;
        }

        double seconds = 0.0;

        if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (next) })
            if (reader->sampleRate > 0)
                seconds = (double) reader->lengthInSamples / reader->sampleRate;

        const juce::ScopedLock sl (lock);
        known[next.getFullPathName()] = seconds;
    }
}

//==============================================================================
AutoCaf::AutoCaf (DeckPanel& deckA, DeckPanel& deckB, DeckEngine& engineA, DeckEngine& engineB, MixerPanel& m)
    : a (deckA), b (deckB), ea (engineA), eb (engineB), mixer (m)
{
    shuffle = Settings::autoCafShuffle();
}

void AutoCaf::announceTrack (int index)
{
    if (! juce::isPositiveAndBelow (index, playlist.size()))
        return;

    announce (T ("Auto-CAF, faixa ") + juce::String (index + 1) + T (" de ") + juce::String (playlist.size())
              + ": " + playlist[index].getFileNameWithoutExtension(), false);
}

void AutoCaf::shufflePlaylist (const juce::File& avoidFirst)
{
    for (int i = playlist.size() - 1; i > 0; --i)
        playlist.swap (i, random.nextInt (i + 1));

    // Na repeticao, a primeira faixa da nova ordem nao repete a ultima que tocou.
    if (playlist.size() > 1 && playlist.getFirst() == avoidFirst)
        playlist.swap (0, 1 + random.nextInt (playlist.size() - 1));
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

    if (shuffle)
        shufflePlaylist ({});

    listChanged();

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
        beginTransition (juce::Time::getMillisecondCounterHiRes());
        return;
    }

    active = target;
    current = first;
    preloaded = -1;
    nowPlaying = playlist[first].getFileNameWithoutExtension();
    mixer.setCrossfaderSilently (sideOf (target));
    panel (target).autoPlay();
    prepareNext();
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

void AutoCaf::beginTransition (double now)
{
    const int incoming = 1 - active;
    fadeSeconds = (double) Settings::autoCafFadeSeconds();

    panel (incoming).autoPlay();
    announceTrack (preloaded);

    if (fadeSeconds <= 0.0)
    {
        // Sem transicao: a proxima ja entra sozinha no ar.
        mixer.setCrossfaderSilently (sideOf (incoming));
        finishFade();
        return;
    }

    // A faixa que entra ja chega no volume cheio (crossfader no centro: os dois decks cheios);
    // dai o crossfader segue ate o lado dela, abaixando so a faixa que esta saindo.
    mixer.setCrossfaderSilently (0.0);
    fading = true;
    fadeStartMs = now;
}

void AutoCaf::finishFade()
{
    fading = false;

    const int old = active;
    panel (old).autoStop();

    active = 1 - old;
    current = preloaded;
    preloaded = -1;

    if (juce::isPositiveAndBelow (current, playlist.size()))
        nowPlaying = playlist[current].getFileNameWithoutExtension();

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
        mixer.setCrossfaderSilently (sideOf (1 - active) * t);   // do centro ate o lado da faixa nova

        if (t >= 1.0)
            finishFade();

        return;
    }

    auto& e = engine (active);

    // Fim da lista com "recomecar" ligado: embaralha de novo, em silencio, e segue.
    if (preloaded < 0 && current + 1 >= playlist.size() && Settings::autoCafRepeat() && playlist.size() > 1)
    {
        const auto last = juce::isPositiveAndBelow (current, playlist.size()) ? playlist[current] : juce::File();
        shufflePlaylist (last);
        current = -1;
        prepareNext();
    }

    // A lista pode ter crescido depois do inicio: carrega a proxima assim que der.
    if (preloaded < 0 && current + 1 < playlist.size())
        prepareNext();

    const double fade = (double) Settings::autoCafFadeSeconds();
    const bool finished = ! e.isPlaying() && e.hasFinished();
    const bool timeToMix = e.isLoaded() && (finished || (fade > 0.0 && e.getRemaining() <= fade));

    if (preloaded >= 0 && timeToMix)
    {
        beginTransition (now);
        return;
    }

    if (preloaded < 0 && current + 1 >= playlist.size() && finished)
    {
        stop (false);
        announce (T ("Auto-CAF terminou a lista."), false);
    }
}

juce::String AutoCaf::describeRemaining()
{
    listChanged();

    double total = 0.0;
    int unknown = 0;

    auto lengthOf = [this, &unknown] (int index)
    {
        double s = 0.0;

        if (! durations.get (playlist[index], s))
            ++unknown;

        return s;
    };

    if (! running)
    {
        if (playlist.isEmpty())
            return T ("Auto-CAF desligado. A lista está vazia.");

        for (int i = 0; i < playlist.size(); ++i)
            total += lengthOf (i);

        juce::String s = T ("Auto-CAF desligado. ") + juce::String (playlist.size())
                         + (playlist.size() == 1 ? T (" faixa") : T (" faixas"));

        if (unknown > 0)
            return s + T (". Ainda calculando a duração, tente de novo em instantes.");

        return s + T (", duração total ") + durationForSpeech (total) + ".";
    }

    // Tocando: o que falta da faixa atual + as proximas, descontando as transicoes.
    const double fade = (double) Settings::autoCafFadeSeconds();
    total = engine (active).getRemaining();
    int after = 0;

    for (int i = juce::jmax (0, current + 1); i < playlist.size(); ++i)
    {
        total += lengthOf (i);
        ++after;
    }

    total -= fade * after;

    juce::String s;
    s << T ("Auto-CAF ligado. Tocando: ") << nowPlaying;

    if (current >= 0)
        s << T (", faixa ") << (current + 1) << T (" de ") << playlist.size();

    s << ". ";

    if (unknown > 0)
        s << T ("Ainda calculando a duração da lista.");
    else
        s << T ("Faltam ") << durationForSpeech (juce::jmax (0.0, total)) << T (" para o fim da lista.");

    if (Settings::autoCafRepeat())
        s << T (" Depois, a lista recomeça.");

    return s;
}
}
