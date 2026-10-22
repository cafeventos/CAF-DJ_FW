#include "DeckEngine.h"

namespace cafdj
{
DeckEngine::DeckEngine (juce::AudioFormatManager& formats, juce::TimeSliceThread& readAheadThread)
    : formatManager (formats), thread (readAheadThread)
{
    transport.addChangeListener (this);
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

    readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);

    // Buffer de leitura antecipada: o disco nunca trava o audio.
    transport.setSource (readerSource.get(), 32768, &thread, sourceRate, 2);

    trackName = file.getFileNameWithoutExtension();
    cuePoint = 0.0;
    return true;
}

void DeckEngine::unload()
{
    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
    trackName.clear();
    cuePoint = 0.0;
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
    resampler.setResamplingRatio (tempoRatio);
}

void DeckEngine::updateGain()
{
    transport.setGain (volume * crossfadeGain);
}

void DeckEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (onPlayStateChanged)
        onPlayStateChanged();
}
}
