#include "AudioFormats.h"
#include "AutoCaf.h"
#include "Lang.h"
#include "Settings.h"
#include "Speech.h"

namespace cafdj
{
//==============================================================================
TrackDurations::TrackDurations()
    : juce::Thread ("CAF-DJ duracao das faixas")
{
    registerAudioFormats (formats);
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

    announce (tr (Txt::AutoCafTrack, index + 1, playlist.size(), playlist[index].getFileNameWithoutExtension()), false);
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
        announce (tr (Txt::AutoCafEmpty));
        return;
    }

    // Play depois do Stop, com a faixa da lista ainda tocando: a automacao so continua de onde
    // estava, sem cortar a musica e sem recomecar a lista (as faixas adicionadas entram na fila).
    for (int d = 0; d < 2; ++d)
    {
        if (resumeFrom > 0 && juce::isPositiveAndBelow (current, playlist.size())
            && engine (d).isPlaying() && engine (d).getFile() == playlist[current])
        {
            running = true;
            fading = false;
            a.automixing = b.automixing = true;
            active = d;
            preloaded = -1;
            resumeFrom = -1;
            listChanged();
            prepareNext();
            announce (tr (Txt::AutoCafResumed, nowPlaying));
            return;
        }
    }

    // Comeca no deck que estiver livre (de preferencia o A).
    const int target = ! ea.isPlaying() ? 0 : (! eb.isPlaying() ? 1 : -1);

    if (target < 0)
    {
        announce (tr (Txt::AutoCafBothPlaying));
        return;
    }

    // Depois do Stop, o Play segue da proxima faixa da lista; do comeco so numa lista nova ou que ja acabou.
    const bool continuing = juce::isPositiveAndBelow (resumeFrom, playlist.size());

    if (shuffle && ! continuing)
        shufflePlaylist ({});

    listChanged();

    // Procura a primeira faixa que abre de verdade.
    int first = continuing ? resumeFrom : 0;
    resumeFrom = -1;

    while (first < playlist.size() && ! panel (target).loadFile (playlist[first]))
        ++first;

    if (first >= playlist.size())
    {
        announce (tr (Txt::AutoCafNoneOpened));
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
    // Guarda o lugar: o proximo Play continua dali.
    if (running)
        resumeFrom = juce::jmax (1, current + 1);

    running = false;
    fading = false;
    preloaded = -1;
    a.automixing = b.automixing = false;

    if (speak)
        announce (tr (Txt::AutoCafStopped));
}

bool AutoCaf::prepareNext()
{
    const int other = 1 - active;

    if (engine (other).isPlaying())
        return false;

    for (int next = current + 1; next < playlist.size(); ++next)
    {
        // A proxima faixa e preparada fora da tela primeiro (o update tenta de novo logo depois):
        // assim a tela nao para no meio da musica.
        if (! DeckEngine::isWarm (playlist[next]) && playlist[next].existsAsFile())
        {
            DeckEngine::warmUp (playlist[next]);
            preloaded = -1;
            return false;
        }

        if (panel (other).loadFile (playlist[next]))
        {
            preloaded = next;
            return true;
        }
    }

    preloaded = -1;
    return false;
}

void AutoCaf::beginTransition (double now, double seconds)
{
    const int incoming = 1 - active;
    fadeSeconds = seconds >= 0.0 ? seconds : (double) Settings::autoCafFadeSeconds();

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

void AutoCaf::playNextNow()
{
    // Uso: trechos editados pelo DJ (desfile), que podem ja ter fade out no proprio arquivo.
    // So depois que a primeira faixa da lista comecou a tocar (decisao do DJ, 23/11).
    if (! running || ! juce::isPositiveAndBelow (current, playlist.size()))
    {
        announce (tr (Txt::AutoCafNextOff));
        return;
    }

    if (fading)
    {
        // A proxima ja esta entrando: o F7 so termina a troca agora.
        mixer.setCrossfaderSilently (sideOf (1 - active));
        finishFade();
        return;
    }

    if (preloaded < 0)
        prepareNext();

    if (preloaded < 0)
    {
        announce (tr (current + 1 >= playlist.size() && ! Settings::autoCafRepeat() ? Txt::AutoCafNextLast
                                                                                   : Txt::AutoCafNextNotReady));
        return;
    }

    if (Settings::autoCafNextMode() == 1)
    {
        beginTransition (juce::Time::getMillisecondCounterHiRes(), 3.0);   // a que sai abaixa em 3 s
        return;
    }

    // Corte seco: a proxima recebe o Play e vai sozinha para o ar; a que sai para na hora.
    beginTransition (juce::Time::getMillisecondCounterHiRes(), 0.0);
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
        resumeFrom = -1;        // a lista acabou: o proximo Play comeca do inicio
        announce (tr (Txt::AutoCafFinished), false);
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
        return tr (Txt::FunctionOff);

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
    s << tr (Txt::AutoCafPlaying, nowPlaying);

    if (current >= 0)
        s << tr (Txt::AutoCafTrackOf, current + 1, playlist.size());

    s << ". ";

    if (unknown > 0)
        s << tr (Txt::AutoCafCalculating);
    else
        s << tr (Txt::AutoCafRemaining, durationForSpeech (juce::jmax (0.0, total)));

    if (Settings::autoCafRepeat())
        s << tr (Txt::AutoCafLoop);

    return s;
}

//==============================================================================
juce::File AutoCaf::playlistFolder()
{
    return Settings::musicFolder().getChildFile ("playlists");
}

bool AutoCaf::savePlaylist (const juce::Array<juce::File>& tracks, const juce::File& destination)
{
    juce::String text = "#EXTM3U\r\n";

    for (auto& f : tracks)
        text << "#EXTINF:-1," << f.getFileNameWithoutExtension() << "\r\n" << f.getFullPathName() << "\r\n";

    destination.getParentDirectory().createDirectory();
    return destination.replaceWithText (text, false, false, nullptr);
}

juce::Array<juce::File> AutoCaf::readPlaylist (const juce::File& list)
{
    juce::Array<juce::File> tracks;
    juce::MemoryBlock data;

    if (! list.loadFileAsData (data))
        return tracks;

    // UTF-8 (com ou sem marca) ou ANSI.
    auto* bytes = static_cast<const char*> (data.getData());
    int size = (int) data.getSize();

    if (size >= 3 && (juce::uint8) bytes[0] == 0xEF && (juce::uint8) bytes[1] == 0xBB && (juce::uint8) bytes[2] == 0xBF)
    {
        bytes += 3;
        size -= 3;
    }

    juce::String text;

    if (juce::CharPointer_UTF8::isValidString (bytes, size))
        text = juce::String::fromUTF8 (bytes, size);
    else
        for (int i = 0; i < size; ++i)
            text += juce::String::charToString ((juce::juce_wchar) (juce::uint8) bytes[i]);

    const bool pls = list.hasFileExtension ("pls");

    for (auto line : juce::StringArray::fromLines (text))
    {
        line = line.trim();

        if (pls)
        {
            // [playlist] / File1=caminho / Title1=... / NumberOfEntries=...
            if (! line.startsWithIgnoreCase ("File") || ! line.containsChar ('='))
                continue;

            line = line.fromFirstOccurrenceOf ("=", false, false).trim();
        }
        else if (line.isEmpty() || line.startsWithChar ('#'))
        {
            continue;
        }

        if (line.startsWithIgnoreCase ("file:"))
            line = juce::URL::removeEscapeChars (line.fromFirstOccurrenceOf ("file:", false, true).trimCharactersAtStart ("/"));

        // Caminho relativo: a partir da pasta da lista.
        const auto f = juce::File::isAbsolutePath (line) ? juce::File (line) : list.getParentDirectory().getChildFile (line);

        if (f.existsAsFile())
            tracks.add (f);
    }

    return tracks;
}
}
