#include "DeckPanel.h"
#include "Speech.h"

namespace cafdj
{
namespace
{
    juce::String percent (double value, int decimals = 0)
    {
        return juce::String (value, decimals).replaceCharacter ('.', ',') + "%";
    }

    juce::String hint (const juce::String& key)
    {
        return T ("Atalho: ") + key;
    }
}

DeckPanel::DeckPanel (const juce::String& deckName, DeckEngine& deckEngine, const DeckKeys& keys)
    : name (deckName), engine (deckEngine)
{
    // O painel inteiro e um grupo: o NVDA anuncia "Deck A, agrupamento" ao entrar nele.
    setTitle (name);
    setFocusContainerType (FocusContainerType::focusContainer);

    titleLabel.setText (name, juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    trackLabel.setText (T ("Nenhuma faixa carregada"), juce::dontSendNotification);
    trackLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (trackLabel);

    timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    timeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (timeLabel);

    auto setupButton = [this] (juce::TextButton& b, const juce::String& text, const juce::String& key)
    {
        b.setButtonText (text);
        b.setHelpText (hint (key));
        addAndMakeVisible (b);
    };

    setupButton (loadButton, T ("Carregar faixa"), keys.load);
    setupButton (playButton, T ("Tocar"), keys.play);
    setupButton (cueButton, T ("Cue"), keys.cue);

    loadButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    cueButton.onClick  = [this] { cue(); };

    // Volume
    volumeLabel.setText (T ("Volume"), juce::dontSendNotification);
    addAndMakeVisible (volumeLabel);
    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, true, 70, 24);
    volumeSlider.setRange (0.0, 100.0, 1.0);
    volumeSlider.setValue (80.0, juce::dontSendNotification);
    volumeSlider.textFromValueFunction = [] (double v) { return percent (v); };
    volumeSlider.setTitle (T ("Volume ") + name);
    volumeSlider.setHelpText (hint (keys.volumeDown + T (" e ") + keys.volumeUp));
    volumeSlider.onValueChange = [this] { engine.setVolume ((float) (volumeSlider.getValue() / 100.0)); };
    addAndMakeVisible (volumeSlider);

    // Tempo (pitch)
    tempoLabel.setText (T ("Tempo"), juce::dontSendNotification);
    addAndMakeVisible (tempoLabel);
    tempoSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    tempoSlider.setTextBoxStyle (juce::Slider::TextBoxRight, true, 70, 24);
    tempoSlider.setRange (-8.0, 8.0, 0.1);
    tempoSlider.setValue (0.0, juce::dontSendNotification);
    tempoSlider.setDoubleClickReturnValue (true, 0.0);
    tempoSlider.textFromValueFunction = [] (double v)
    {
        if (std::abs (v) < 0.05)
            return T ("0% (original)");
        return (v > 0 ? juce::String ("+") : juce::String()) + percent (v, 1);
    };
    tempoSlider.setTitle (T ("Tempo ") + name);
    tempoSlider.setHelpText (hint (keys.tempoDown + T (" e ") + keys.tempoUp));
    tempoSlider.onValueChange = [this] { engine.setTempoPercent (tempoSlider.getValue()); };
    addAndMakeVisible (tempoSlider);

    // Ordem do Tab dentro do deck.
    loadButton.setExplicitFocusOrder (1);
    playButton.setExplicitFocusOrder (2);
    cueButton.setExplicitFocusOrder (3);
    volumeSlider.setExplicitFocusOrder (4);
    tempoSlider.setExplicitFocusOrder (5);

    engine.setVolume (0.8f);
    engine.onPlayStateChanged = [this] { playStateChanged(); };
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (T ("Carregar faixa no ") + name,
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.wma");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();

        if (file == juce::File())
            return; // cancelado

        if (engine.isPlaying())
        {
            announce (name + T (" está tocando. Pause antes de carregar outra faixa."));
            return;
        }

        if (! engine.load (file))
        {
            announce (T ("Não consegui abrir o arquivo ") + file.getFileName());
            return;
        }

        trackLabel.setText (engine.getTrackName(), juce::dontSendNotification);
        warnedThirtySeconds = false;
        updatePlayButton();
        refresh();

        announce (name + T (" carregado: ") + engine.getTrackName()
                  + T (". Duração ") + timeForSpeech (engine.getLength()));
    });
}

void DeckPanel::togglePlay()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio. Carregue uma faixa primeiro."));
        return;
    }

    if (engine.isPlaying())
    {
        userStopped = true;
        engine.stop();
        announce (name + T (" pausado em ") + timeShort (engine.getPosition()));
    }
    else
    {
        userStopped = false;
        engine.play();
        announce (name + T (" tocando"));
    }

    updatePlayButton();
}

void DeckPanel::cue()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    if (engine.isPlaying())
    {
        // Tocando: volta para o ponto de cue e pausa.
        userStopped = true;
        engine.stop();
        engine.setPosition (engine.getCuePoint());
        announce (name + T (" voltou ao cue, ") + timeShort (engine.getCuePoint()));
    }
    else
    {
        // Parado: marca o cue onde a faixa esta agora.
        engine.setCuePoint (engine.getPosition());
        announce (T ("Cue do ") + name + T (" marcado em ") + timeShort (engine.getCuePoint()));
    }

    updatePlayButton();
    refresh();
}

void DeckPanel::seek (double deltaSeconds)
{
    if (! engine.isLoaded())
        return;

    engine.setPosition (engine.getPosition() + deltaSeconds);

    if (engine.getRemaining() > 31.0)
        warnedThirtySeconds = false;

    refresh();
    announce (timeShort (engine.getPosition()));
}

void DeckPanel::nudgeTempo (double deltaPercent)
{
    tempoSlider.setValue (tempoSlider.getValue() + deltaPercent, juce::sendNotificationSync);
    announce (T ("Tempo ") + name + " " + tempoText());
}

void DeckPanel::nudgeVolume (double delta)
{
    volumeSlider.setValue (volumeSlider.getValue() + delta, juce::sendNotificationSync);
    announce (T ("Volume ") + name + " " + volumeText());
}

void DeckPanel::announceStatus()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    juce::String s;
    s << name << ", " << engine.getTrackName() << ". "
      << (engine.isPlaying() ? T ("Tocando") : T ("Parado")) << ". "
      << T ("Faltam ") << timeForSpeech (engine.getRemaining()) << ". "
      << T ("Volume ") << volumeText() << ". "
      << T ("Tempo ") << tempoText() << ".";

    announce (s);
}

void DeckPanel::refresh()
{
    if (! engine.isLoaded())
        return;

    timeLabel.setText (timeShort (engine.getPosition()) + " / " + timeShort (engine.getLength())
                           + T ("   (faltam ") + timeShort (engine.getRemaining()) + ")",
                       juce::dontSendNotification);

    // Aviso falado quando faltam 30 segundos: hora de preparar a proxima faixa.
    if (engine.isPlaying() && engine.getLength() > 60.0
        && engine.getRemaining() <= 30.0 && ! warnedThirtySeconds)
    {
        warnedThirtySeconds = true;
        announce (name + T (": faltam 30 segundos"), false);
    }
}

void DeckPanel::playStateChanged()
{
    updatePlayButton();

    if (! engine.isPlaying() && engine.hasFinished() && ! userStopped)
        announce (name + T (": a faixa terminou"), false);
}

void DeckPanel::updatePlayButton()
{
    playButton.setButtonText (engine.isPlaying() ? T ("Pausar") : T ("Tocar"));
}

juce::String DeckPanel::volumeText()   { return volumeSlider.getTextFromValue (volumeSlider.getValue()); }
juce::String DeckPanel::tempoText()    { return tempoSlider.getTextFromValue (tempoSlider.getValue()); }

void DeckPanel::paint (juce::Graphics& g)
{
    g.setColour (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId).brighter (0.08f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (4.0f), 8.0f);
}

void DeckPanel::resized()
{
    auto area = getLocalBounds().reduced (16);

    titleLabel.setBounds (area.removeFromTop (34));
    trackLabel.setBounds (area.removeFromTop (26));
    timeLabel.setBounds (area.removeFromTop (26));
    area.removeFromTop (10);

    loadButton.setBounds (area.removeFromTop (40));
    area.removeFromTop (8);

    auto row = area.removeFromTop (40);
    playButton.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 0).withTrimmedRight (4));
    cueButton.setBounds (row.withTrimmedLeft (4));
    area.removeFromTop (14);

    volumeLabel.setBounds (area.removeFromTop (22));
    volumeSlider.setBounds (area.removeFromTop (32));
    area.removeFromTop (8);

    tempoLabel.setBounds (area.removeFromTop (22));
    tempoSlider.setBounds (area.removeFromTop (32));
}
}
