#include "DeckPanel.h"
#include "Speech.h"
#include "Settings.h"

namespace cafdj
{
namespace
{
    juce::String percent (double value, int decimals = 0)
    {
        return juce::String (value, decimals).replaceCharacter ('.', ',') + "%";
    }

    juce::String secondsText (double s)
    {
        juce::String n = juce::String (s, s < 1.0 ? 2 : (s < 10.0 ? 1 : 0)).replaceCharacter ('.', ',');

        if (n.containsChar (','))
            n = n.trimCharactersAtEnd ("0").trimCharactersAtEnd (",");

        return n + (std::abs (s - 1.0) < 0.001 ? T (" segundo") : T (" segundos"));
    }

    juce::String hint (const juce::String& action, const juce::String& key)
    {
        return action + T (". Atalho: ") + key;
    }
}

DeckPanel::DeckPanel (const juce::String& deckLetter, DeckEngine& deckEngine, const DeckKeys& keys, const Palette& p)
    : letter (deckLetter), name (T ("Deck ") + deckLetter), engine (deckEngine), palette (p),
      waveform (deckEngine, { p.button, p.text, p.thumb,
                             deckLetter == "A" ? Brasil::azul : juce::Colour (0xffc8102e) })
{
    // O painel inteiro e um grupo: o NVDA anuncia "Deck A, agrupamento" ao entrar nele.
    setTitle (name);
    setFocusContainerType (FocusContainerType::focusContainer);

    titleLabel.setText (name.toUpperCase(), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    trackLabel.setText (T ("Nenhuma faixa carregada"), juce::dontSendNotification);
    trackLabel.setFont (juce::FontOptions (18.0f));
    trackLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (trackLabel);

    timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    timeLabel.setFont (juce::FontOptions (18.0f));
    timeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (timeLabel);

    addAndMakeVisible (waveform);

    // Nomes curtos e objetivos: "Deck A", "Play A", "Cue A".
    loadButton.setButtonText (name);
    loadButton.setHelpText (hint (T ("Carregar faixa"), keys.load));
    addAndMakeVisible (loadButton);

    playButton.setButtonText (T ("Play ") + letter);
    playButton.setHelpText (hint (T ("Tocar ou pausar"), keys.play));
    playButton.setToggleable (true);   // o NVDA diz "pressionado" enquanto toca
    addAndMakeVisible (playButton);

    cueButton.setButtonText (T ("Cue ") + letter);
    cueButton.setHelpText (hint (T ("Parado, marca o cue. Tocando, volta ao cue"), keys.cue));
    addAndMakeVisible (cueButton);

    loadButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    cueButton.onClick  = [this] { cue(); };

    // Tempo (pitch)
    tempoLabel.setText (T ("Tempo"), juce::dontSendNotification);
    tempoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (tempoLabel);
    tempoSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    tempoSlider.setTextBoxStyle (juce::Slider::TextBoxRight, true, 110, 26);
    tempoSlider.setRange (-8.0, 8.0, 0.1);
    tempoSlider.setValue (0.0, juce::dontSendNotification);
    tempoSlider.setDoubleClickReturnValue (true, 0.0);
    tempoSlider.textFromValueFunction = [] (double v)
    {
        if (std::abs (v) < 0.05)
            return T ("0% (original)");
        return (v > 0 ? juce::String ("+") : juce::String()) + percent (v, 1);
    };
    tempoSlider.setTitle (T ("Tempo ") + letter);
    tempoSlider.setHelpText (hint (T ("Tempo"), keys.tempoDown + T (" e ") + keys.tempoUp));
    tempoSlider.onValueChange = [this] { engine.setTempoPercent (tempoSlider.getValue()); };
    tempoSlider.updateText();
    addAndMakeVisible (tempoSlider);

    // Efeitos: Filtro, Eco e Reverb (botoes de alternancia: o NVDA diz "pressionado" quando ligado).
    effectsLabel.setText (T ("Efeitos"), juce::dontSendNotification);
    effectsLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (effectsLabel);

    eqLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (eqLabel);
    updateEqLabel();

    const juce::String effectKeys[] = { keys.volumeDown == "1" ? "3" : "6",
                                        keys.volumeDown == "1" ? "4" : "7",
                                        keys.volumeDown == "1" ? "5" : "8" };

    for (int i = 0; i < DeckEffects::numEffects; ++i)
    {
        auto fx = (DeckEffects::Effect) i;
        auto& b = effectButtons[i];
        b.setButtonText (DeckEffects::nameOf (fx) + " " + letter);
        b.setHelpText (hint (T ("Liga ou desliga o efeito"), effectKeys[i]));
        b.setToggleable (true);
        b.onClick = [this, fx] { toggleEffect (fx); };
        // So mouse: fora do Tab (quem usa teclado tem os atalhos 3 a 8).
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    // Ordem do Tab dentro do deck.
    loadButton.setExplicitFocusOrder (1);
    playButton.setExplicitFocusOrder (2);
    cueButton.setExplicitFocusOrder (3);
    tempoSlider.setExplicitFocusOrder (4);

    applyPalette (*this, palette);

    engine.onPlayStateChanged = [this] { playStateChanged(); };
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (T ("Carregar faixa no ") + name,
                                                   Settings::musicFolder(),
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

        loadFromLibrary (file);
    });
}

void DeckPanel::loadFromLibrary (const juce::File& file)
{
    if (engine.isPlaying())
    {
        announce (name + T (" está tocando. Pause antes de carregar outra faixa."));
        return;
    }

    if (loadFile (file))
    {
        juce::String s = name + T (" carregado: ") + engine.getTrackName()
                         + T (". Duração ") + timeForSpeech (engine.getLength());

        int cues = 0;

        for (int i = 0; i < HotCues::count; ++i)
            if (engine.hasHotCue (i))
                ++cues;

        if (cues == 1)     s << T (". 1 hot cue");
        else if (cues > 1) s << ". " << cues << T (" hot cues");

        announce (s);
    }
}

void DeckPanel::hotCue (int index, bool erase)
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    const juce::String n = T ("Hot cue ") + juce::String (index + 1);

    if (erase)
    {
        // So confirma que o pad ficou vazio: "Pad B3 vazio".
        engine.clearHotCue (index);
        announce (T ("Pad ") + letter + juce::String (index + 1) + T (" vazio"));
    }
    else if (! engine.hasHotCue (index))
    {
        // Marcar e silencioso: o pad acende e a marca aparece na forma de onda.
        engine.setHotCue (index, engine.getPosition());
    }
    else
    {
        // Pula para o ponto; tocando continua tocando, parado continua parado.
        engine.setPosition (engine.getHotCue (index));
        warnedThirtySeconds = engine.getRemaining() <= 30.0;

        if (! engine.isPlaying())
            announce (n + ", " + timeShort (engine.getHotCue (index)));
    }

    refresh();
}

void DeckPanel::loopIn()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    auto& loop = engine.getLoop();

    if (loop.isActive())
        loop.exit();

    pendingLoopIn = engine.getPosition();
    announce (T ("Loop In ") + letter);
}

void DeckPanel::loopOut()
{
    if (! engine.isLoaded())
        return;

    if (pendingLoopIn < 0.0)
    {
        announce (T ("Marque o Loop In primeiro, ") + letter);
        return;
    }

    const double length = engine.getPosition() - pendingLoopIn;

    if (length < 0.05)
    {
        announce (T ("Loop curto demais, ") + letter);
        return;
    }

    if (length > DeckLoop::maxSeconds)
    {
        announce (T ("Loop maior que 32 segundos, ") + letter + T (". Marque o Loop In de novo"));
        pendingLoopIn = -1.0;
        return;
    }

    if (engine.getLoop().activate (pendingLoopIn, engine.getPosition(), true, false))
        announce (T ("Loop ") + letter + ", " + secondsText (length));
    else
        announce (T ("Não consegui criar o loop"));

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::reloopExit()
{
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (loop.isActive())
    {
        loop.exit();
        announce (T ("Loop ") + letter + " Off");
    }
    else if (loop.reloop())
    {
        announce (T ("Reloop ") + letter);
    }
    else
    {
        announce (T ("Nenhum loop guardado, ") + letter);
    }

    refresh();
}

void DeckPanel::reloopAndStop()
{
    if (! engine.isLoaded())
        return;

    if (! engine.getLoop().hasLoop())
    {
        announce (T ("Nenhum loop guardado, ") + letter);
        return;
    }

    if (engine.isPlaying())
    {
        userStopped = true;
        engine.stop();

        if (onUserStop)
            onUserStop();
    }

    engine.getLoop().reloop();
    updatePlayButton();
    announce (T ("Reloop ") + letter + T (", parado"));
    refresh();
}

void DeckPanel::loopResize (double factor)
{
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (! loop.hasLoop())
    {
        announce (T ("Nenhum loop, ") + letter);
        return;
    }

    if (loop.resize (factor))
        announce (T ("Loop ") + letter + ", " + secondsText (loop.length()));
    else
        announce (T ("Limite do loop, ") + letter + ", " + secondsText (loop.length()));

    refresh();
}

void DeckPanel::autoLoop (double seconds)
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    auto& loop = engine.getLoop();

    // O mesmo pad de novo, com o loop ligado: sai do loop.
    if (loop.isActive() && std::abs (loop.length() - seconds) < 0.01)
    {
        loop.exit();
        announce (T ("Loop ") + letter + " Off");
        return;
    }

    const double now = engine.getPosition();

    // Ja repetindo outro loop: o novo comeca daqui mesmo e volta na hora certa.
    if (loop.activate (now, now + seconds, false, loop.isRepeating()))
        announce (T ("Loop ") + letter + ", " + secondsText (seconds));
    else
        announce (T ("Não consegui criar o loop"));

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::jump (double seconds)
{
    if (! engine.isLoaded())
        return;

    engine.setPosition (engine.getPosition() + seconds);

    if (engine.getRemaining() > 31.0)
        warnedThirtySeconds = false;

    refresh();

    if (! engine.isPlaying())
        announce (timeShort (engine.getPosition()));
}

juce::String DeckPanel::setTrimFromController (double value01)
{
    return T ("Trim ") + letter + ", " + engine.setTrimKnob (value01);
}

void DeckPanel::setEffect (DeckEffects::Effect fx, bool on)
{
    if (engine.getEffects().isOn (fx) != on)
        engine.getEffects().toggle (fx);

    updateEffectButtons();
}

bool DeckPanel::loadFile (const juce::File& file)
{
    {
        if (! engine.load (file))
        {
            announce (T ("Não consegui abrir o arquivo ") + file.getFileName());
            return false;
        }

        trackLabel.setText (engine.getTrackName(), juce::dontSendNotification);
        waveform.setFile (file);

        // Opcoes da guia Efeitos, em Config.
        if (Settings::resetEffectsOnLoad())
            engine.getEffects().allEffectsOff();

        if (Settings::resetEqOnLoad())
            engine.getEffects().resetEq();

        updateEffectButtons();
        updateEqLabel();
        warnedThirtySeconds = false;
        updatePlayButton();
        refresh();
        return true;
    }
}

void DeckPanel::autoPlay()
{
    userStopped = false;
    engine.play();
    updatePlayButton();
}

void DeckPanel::autoStop()
{
    userStopped = true;
    engine.stop();
    updatePlayButton();
}

void DeckPanel::togglePlay()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio. Carregue uma faixa primeiro."));
        updatePlayButton();
        return;
    }

    if (engine.isPlaying())
    {
        userStopped = true;
        engine.stop();
        announce (name + T (" pausado em ") + timeShort (engine.getPosition()));

        if (onUserStop)
            onUserStop();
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

    if (engine.isPlaying() && automixing && ! Settings::autoCafCueStops())
    {
        // Opcao da secao Auto-CAF: o Cue nao para a musica durante a mixagem automatica.
        announce (T ("Cue ") + letter + T (" bloqueado pelo Auto-CAF"));
        return;
    }

    if (engine.isPlaying())
    {
        // Tocando: volta para o ponto de cue e pausa.
        userStopped = true;
        engine.stop();
        engine.setPosition (engine.getCuePoint());
        announce (T ("Cue ") + letter + T (": voltou para ") + timeShort (engine.getCuePoint()));

        if (onUserStop)
            onUserStop();
    }
    else
    {
        // Parado: marca o cue onde a faixa esta agora.
        engine.setCuePoint (engine.getPosition());
        announce (T ("Cue ") + letter + T (" marcado em ") + timeShort (engine.getCuePoint()));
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
    announce (T ("Tempo ") + letter + " " + tempoText());
}

void DeckPanel::unload()
{
    // Nunca tira o disco que esta tocando.
    if (engine.isPlaying())
    {
        announce (T ("Tocando, ") + letter);
        return;
    }

    if (engine.isLoaded())
    {
        engine.unload();
        waveform.clear();
        trackLabel.setText (T ("Nenhuma faixa carregada"), juce::dontSendNotification);
        timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
        warnedThirtySeconds = false;
        updatePlayButton();
    }

    announce (T ("Vazio, ") + letter);
}

void DeckPanel::toggleEffect (DeckEffects::Effect fx)
{
    const bool on = engine.getEffects().toggle (fx);
    updateEffectButtons();
    announce (DeckEffects::nameOf (fx) + ", " + letter + (on ? ", On" : ", Off"));
}

void DeckPanel::nudgeEq (DeckEffects::Band band, int direction)
{
    const auto value = engine.getEffects().nudgeEq (band, direction);
    updateEqLabel();
    announce (DeckEffects::nameOf (band) + ", " + letter + ", " + value);
}

void DeckPanel::updateEqLabel()
{
    auto& fx = engine.getEffects();
    eqLabel.setText ("EQ:  " + T ("Agudo ") + fx.eqText (DeckEffects::high)
                       + T ("   Médio ") + fx.eqText (DeckEffects::mid)
                       + T ("   Grave ") + fx.eqText (DeckEffects::low),
                     juce::dontSendNotification);
}

void DeckPanel::backspin()
{
    // Sem aviso falado: o proprio som do vinil voltando ja diz tudo.
    if (! engine.isPlaying())
        return;

    userStopped = true;
    engine.backspin();
    updatePlayButton();

    if (onUserStop)
        onUserStop();
}

void DeckPanel::updateEffectButtons()
{
    for (int i = 0; i < DeckEffects::numEffects; ++i)
        effectButtons[i].setToggleState (engine.getEffects().isOn ((DeckEffects::Effect) i), juce::dontSendNotification);
}

juce::String DeckPanel::setTempoFromController (double percent)
{
    tempoSlider.setValue (percent, juce::sendNotificationSync);
    return T ("Tempo ") + letter + " " + tempoText();
}

juce::String DeckPanel::setEqFromController (DeckEffects::Band band, double value01)
{
    const auto value = engine.getEffects().setEqKnob (band, value01);
    updateEqLabel();
    return DeckEffects::nameOf (band) + ", " + letter + ", " + value;
}

juce::String DeckPanel::setFilterFromController (double value)
{
    return T ("Filtro ") + letter + ", " + engine.getEffects().setFilterKnob (value);
}

juce::String DeckPanel::toggleHeadphoneCue (bool hasHeadphoneOutput)
{
    const bool on = ! engine.isHeadphoneCue();
    engine.setHeadphoneCue (on);

    juce::String s = T ("Fone ") + letter + (on ? ", On" : ", Off");

    if (on && ! hasHeadphoneOutput)
        s << T (". Atenção: a placa de som escolhida não tem saída separada para o fone.");

    return s;
}

void DeckPanel::jumpToStart()
{
    if (! engine.isLoaded())
        return;

    engine.setPosition (0.0);
    refresh();
    announce (T ("Início ") + letter);
}

void DeckPanel::cuePlay()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    engine.setPosition (engine.getCuePoint());

    if (! engine.isPlaying())
    {
        userStopped = false;
        engine.play();
    }

    updatePlayButton();
    refresh();
}

void DeckPanel::resetTempo()
{
    tempoSlider.setValue (0.0, juce::sendNotificationSync);
    announce (T ("Tempo ") + letter + T (" no original"));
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
      << T ("Faltam ") << timeForSpeech (engine.getRemaining()) << ". ";

    if (volumeTextProvider)
        s << T ("Volume ") << volumeTextProvider() << ". ";

    s << T ("Tempo ") << tempoText() << ".";

    // Trim fora do 0 dB: avisa (no mudo, o deck nao sai nas caixas).
    const float trim = engine.getTrimGain();

    if (trim <= 0.0f)
        s << T (" Trim no mudo!");
    else if (std::abs (juce::Decibels::gainToDecibels (trim)) >= 0.5f)
        s << T (" Trim ") << (trim > 1.0f ? "+" : "") << juce::roundToInt (juce::Decibels::gainToDecibels (trim)) << " dB.";

    juce::StringArray fxOn;

    for (int i = 0; i < DeckEffects::numEffects; ++i)
        if (engine.getEffects().isOn ((DeckEffects::Effect) i))
            fxOn.add (DeckEffects::nameOf ((DeckEffects::Effect) i));

    if (! fxOn.isEmpty())
        s << T (" Efeitos ligados: ") << fxOn.joinIntoString (", ") << ".";

    auto& fx = engine.getEffects();

    if (! fx.isEqFlat())
        s << T (" Equalizador: agudo ") << fx.eqText (DeckEffects::high)
          << T (", médio ") << fx.eqText (DeckEffects::mid)
          << T (", grave ") << fx.eqText (DeckEffects::low) << ".";

    announce (s);
}

void DeckPanel::refresh (bool updateText)
{
    if (! engine.isLoaded())
        return;

    waveform.repaint();

    if (! updateText)
        return;

    timeLabel.setText (timeShort (engine.getPosition()) + " / " + timeShort (engine.getLength())
                           + T ("   (faltam ") + timeShort (engine.getRemaining()) + ")",
                       juce::dontSendNotification);

    // Aviso falado quando faltam 30 segundos: hora de preparar a proxima faixa.
    if (engine.isPlaying() && engine.getLength() > 60.0 && ! automixing
        && engine.getRemaining() <= 30.0 && ! warnedThirtySeconds)
    {
        warnedThirtySeconds = true;
        announce (name + T (": faltam 30 segundos"), false);
    }
}

void DeckPanel::playStateChanged()
{
    updatePlayButton();

    if (! engine.isPlaying() && engine.hasFinished() && ! userStopped && ! automixing)
        announce (name + T (": a faixa terminou"), false);
}

void DeckPanel::updatePlayButton()
{
    playButton.setToggleState (engine.isPlaying(), juce::dontSendNotification);
}

juce::String DeckPanel::tempoText()    { return tempoSlider.getTextFromValue (tempoSlider.getValue()); }

void DeckPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (palette.background);
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (palette.text.withAlpha (0.25f));
    g.drawRoundedRectangle (r, 14.0f, 2.0f);
}

void DeckPanel::resized()
{
    auto area = getLocalBounds().reduced (24);

    titleLabel.setBounds (area.removeFromTop (40));
    trackLabel.setBounds (area.removeFromTop (30));
    timeLabel.setBounds (area.removeFromTop (30));
    area.removeFromTop (8);
    waveform.setBounds (area.removeFromTop (80));
    area.removeFromTop (14);

    loadButton.setBounds (area.removeFromTop (56));
    area.removeFromTop (12);

    auto row = area.removeFromTop (62);
    playButton.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (6));
    cueButton.setBounds (row.withTrimmedLeft (6));
    area.removeFromTop (20);

    area.removeFromTop (6);
    tempoLabel.setBounds (area.removeFromTop (24));
    tempoSlider.setBounds (area.removeFromTop (40));

    area.removeFromTop (8);
    effectsLabel.setBounds (area.removeFromTop (24));
    auto fxRow = area.removeFromTop (44);
    const int w = fxRow.getWidth() / DeckEffects::numEffects;

    for (auto& b : effectButtons)
        b.setBounds (fxRow.removeFromLeft (w).reduced (4, 0));

    area.removeFromTop (6);
    eqLabel.setBounds (area.removeFromTop (24));
}
}
