#include "DeckEngine.h"
#include "Speech.h"

namespace cafdj
{
DeckEngine::DeckEngine (juce::AudioFormatManager& formats, juce::TimeSliceThread& readAheadThread)
    : formatManager (formats), thread (readAheadThread)
{
    transport.addChangeListener (this);
    hotCues.fill (-1.0);
    updateGain();
}

DeckEngine::~DeckEngine()
{
    transport.removeChangeListener (this);
    transport.setSource (nullptr);
}

bool DeckEngine::load (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr)
        return false;

    const double sourceRate = reader->sampleRate;

    transport.stop();
    transport.setSource (nullptr);
    loop.setFile (file);

    readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);

    // Buffer de leitura antecipada: o disco nunca trava o audio.
    transport.setSource (readerSource.get(), 32768, &thread, sourceRate, 2);

    trackName = file.getFileNameWithoutExtension();
    currentFile = file;
    hotCues = HotCues::load (file);
    cuePoint = 0.0;

    // BPM e tom das tags do arquivo, e o BPM e grid guardados desta faixa (se ja foi analisada antes).
    tags = Tags::read (file);
    TrackBeats b;
    Beats::load (file, b);

    // A correcao do DJ (tap, dobro, metade) vale mais; depois a tag do arquivo; depois a analise.
    if (b.known() && ! b.fromTap && tags.bpm > 0.0 && std::abs (b.bpm - tags.bpm) > 0.05)
        b = TrackBeats();       // a tag mudou ou a analise antiga discordava: analisa de novo com a tag
    beatBpm.store (b.bpm);
    beatAnchor.store (b.anchor);
    beatFromTap.store (b.fromTap);
    return true;
}

void DeckEngine::unload()
{
    transport.stop();
    transport.setSource (nullptr);
    loop.setFile ({});
    readerSource.reset();
    trackName.clear();
    currentFile = juce::File();
    hotCues.fill (-1.0);
    tags = TrackTags();
    beatBpm.store (0.0);
    beatAnchor.store (0.0);
    metronome.store (false);
    cuePoint = 0.0;
}

void DeckEngine::setHotCue (int index, double seconds)
{
    if (! isLoaded() || ! juce::isPositiveAndBelow (index, HotCues::count))
        return;

    hotCues[(size_t) index] = juce::jlimit (0.0, juce::jmax (0.0, getLength()), seconds);
    HotCues::save (currentFile, hotCues);
}

void DeckEngine::clearHotCue (int index)
{
    if (! isLoaded() || ! juce::isPositiveAndBelow (index, HotCues::count))
        return;

    hotCues[(size_t) index] = -1.0;
    HotCues::save (currentFile, hotCues);
}

juce::String DeckEngine::setTrimKnob (double v)
{
    v = juce::jlimit (0.0, 1.0, v);

    // Meio do knob (com uma folguinha) = 0 dB; esquerda ate -24 dB e, no fim, mudo; direita ate +9 dB.
    double db = 0.0;

    if (v < 0.01)
    {
        trimGain.store (0.0f);
        return T ("mudo");
    }

    if (v < 0.49)       db = -24.0 * (0.49 - v) / 0.48;
    else if (v > 0.51)  db = 9.0 * (v - 0.51) / 0.49;

    trimGain.store (juce::Decibels::decibelsToGain ((float) db));

    const int rounded = juce::roundToInt (db);
    return (rounded > 0 ? "+" : "") + juce::String (rounded) + " dB";
}

void DeckEngine::play()
{
    if (! isLoaded())
        return;

    if (hasFinished())
        transport.setPosition (cuePoint);

    transport.start();
}

void DeckEngine::backspin()
{
    if (! isPlaying() || effects.isBackspinning())
        return;

    const double distance = effects.startBackspin (tempoRatio);
    transport.stop();
    // Depois do backspin, a faixa fica parada onde o "vinil" parou de girar.
    setPosition (getPosition() - distance);
}

void DeckEngine::stop()
{
    transport.stop();
}

void DeckEngine::setPosition (double seconds)
{
    // Mudar a posicao da faixa sai do loop (ele fica guardado para o RELOOP).
    loop.cancel();
    transport.setPosition (juce::jlimit (0.0, juce::jmax (0.0, getLength()), seconds));
}

void DeckEngine::setVolume (float newVolume)
{
    volume = juce::jlimit (0.0f, 1.0f, newVolume);
    updateGain();
}

void DeckEngine::setCrossfadeGain (float gain)
{
    crossfadeGain = juce::jlimit (0.0f, 1.0f, gain);
    updateGain();
}

void DeckEngine::setTempoPercent (double percent)
{
    // Acima de 1.0 toca mais rapido. Neste prototipo o tom acompanha o tempo,
    // como num toca-discos; trava de tom (key lock) vem numa proxima etapa.
    tempoRatio = 1.0 + percent / 100.0;
    applyRatio();
}

void DeckEngine::updateGain()
{
    // O volume e o crossfader sao aplicados na mixagem (caixas). O fone recebe o som antes
    // deles, como num mixer de verdade: assim da para ouvir a proxima faixa com o fader baixo.
    masterGain.store (volume * crossfadeGain);
}

void DeckEngine::nudge (double percent)
{
    // Jog da controladora: acelera ou freia um pouquinho, como empurrar o prato do vinil.
    pitchBend = juce::jlimit (-10.0, 10.0, pitchBend + percent);
    applyRatio();
}

void DeckEngine::decayNudge()
{
    if (std::abs (pitchBend) < 0.01)
    {
        if (std::abs (pitchBend) > 0.0)
        {
            pitchBend = 0.0;
            applyRatio();
        }

        return;
    }

    pitchBend *= 0.55;
    applyRatio();
}

void DeckEngine::applyRatio()
{
    const double ratio = juce::jmax (0.05, tempoRatio * (1.0 + pitchBend / 100.0));
    playRatio.store (ratio);
    resampler.setResamplingRatio (ratio);
}

void DeckEngine::setBeats (const TrackBeats& b)
{
    beatBpm.store (b.bpm);
    beatAnchor.store (b.anchor);
    beatFromTap.store (b.fromTap);

    if (b.known() && currentFile != juce::File())
        Beats::save (currentFile, b);
}

void DeckEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (onPlayStateChanged)
        onPlayStateChanged();
}
}
