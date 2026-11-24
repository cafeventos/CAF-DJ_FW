#include "SlowLog.h"
#include "Watchdog.h"
#include "DeckPanel.h"
#include "Speech.h"
#include "Settings.h"
#include "Beats.h"
#include "Tags.h"
#include "KeyDetect.h"
#include "Lang.h"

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
        // (Com 0 casas, o juce::String usaria todas: "15,9953". Por isso, de 10 s para cima, arredonda.)
        juce::String n = s >= 10.0 ? juce::String (juce::roundToInt (s))
                                   : juce::String (s, s < 1.0 ? 2 : 1).replaceCharacter ('.', ',');

        if (n.containsChar (','))
            n = n.trimCharactersAtEnd ("0").trimCharactersAtEnd (",");

        return tr (std::abs (s - 1.0) < 0.001 ? Txt::SecondOne : Txt::SecondsMany, n);
    }

    juce::String hint (const juce::String& action, const juce::String& key)
    {
        return tr (Txt::ShortcutHint, action, key);
    }
}

DeckPanel::DeckPanel (const juce::String& deckLetter, DeckEngine& deckEngine, const DeckKeys& keys, const Palette& p)
    : letter (deckLetter), name (tr (Txt::DeckName, deckLetter)), engine (deckEngine), palette (p),
      // A onda e a grade na cor do deck (verde = A, azul = B), a agulha em amarelo: a mesma regra
      // de cor da tela inteira.
      waveform (deckEngine, { Tema::fundoCtrl, p.accent, Tema::amarelo, Tema::gelo }),
      gridView (deckEngine, waveform.getThumbnail(),
                { Tema::fundoCtrl, p.accent.withAlpha (0.45f), Tema::linha.brighter (0.2f), p.accent, Tema::amarelo })
{
    // O painel inteiro e um grupo: o NVDA anuncia "Deck A, agrupamento" ao entrar nele.
    setTitle (name);
    setFocusContainerType (FocusContainerType::focusContainer);

    // A letra do deck, grande, e o que diz a tres metros de distancia qual lado e qual. O NVDA
    // continua anunciando "Deck A" pelo titulo do grupo e pelo titulo deste rotulo.
    titleLabel.setText (deckLetter.toUpperCase(), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (56.0f, juce::Font::bold));
    titleLabel.setTitle (name);
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel);

    trackLabel.setText (tr (Txt::NoTrackLoaded), juce::dontSendNotification);
    trackLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    trackLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (trackLabel);

    timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    timeLabel.setFont (juce::FontOptions (18.0f));
    timeLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (timeLabel);

    addAndMakeVisible (waveform);
    addAndMakeVisible (gridView);

    // Nomes curtos e objetivos: "Deck A", "Play A", "Cue A".
    loadButton.setButtonText (name);
    loadButton.setHelpText (hint (tr (Txt::LoadTrackHint), keys.load));
    addAndMakeVisible (loadButton);

    playButton.setButtonText (tr (Txt::PlayButton, letter));
    playButton.setHelpText (hint (tr (Txt::PlayHint), keys.play));
    playButton.setToggleable (true);   // o NVDA diz "pressionado" enquanto toca
    addAndMakeVisible (playButton);

    cueButton.setButtonText (tr (Txt::CueButton, letter));
    cueButton.getProperties().set ("icone", "cue");
    playButton.getProperties().set ("icone", "play");
    cueButton.setHelpText (hint (tr (Txt::CueHint), keys.cue));
    addAndMakeVisible (cueButton);

    // Na janela principal, a barra de espaco e o tap (Enter aciona os botoes).
    for (auto* b : { &loadButton, &playButton, &cueButton })
        b->spaceActivates = false;

    loadButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    cueButton.onClick  = [this] { cue(); };

    // Tempo (pitch)
    tempoLabel.setText (tr (Txt::TempoLabel), juce::dontSendNotification);
    tempoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (tempoLabel);
    tempoSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    tempoSlider.setTextBoxStyle (juce::Slider::TextBoxRight, true, 110, 26);
    tempoSlider.setRange (-8.0, 8.0, 0.01);   // passo fino, para o Sync acertar o BPM
    tempoSlider.setValue (0.0, juce::dontSendNotification);
    tempoSlider.setDoubleClickReturnValue (true, 0.0);
    tempoSlider.textFromValueFunction = [] (double v)
    {
        if (std::abs (v) < 0.005)
            return tr (Txt::TempoZero);
        const bool fine = std::abs (v * 10.0 - std::round (v * 10.0)) > 0.05;
        return (v > 0 ? juce::String ("+") : juce::String()) + percent (v, fine ? 2 : 1);
    };
    tempoSlider.setTitle (tr (Txt::TempoTitle, letter));
    tempoSlider.setHelpText (hint (tr (Txt::TempoLabel), keys.tempo));
    tempoSlider.onValueChange = [this] { engine.setTempoPercent (tempoSlider.getValue()); };
    tempoSlider.updateText();
    addAndMakeVisible (tempoSlider);

    // Efeitos: Filtro LP, Eco, Reverb, Filtro HP, Flanger, Phaser e Loop Out (botoes de alternancia: o NVDA diz "pressionado" quando ligado).
    effectsLabel.setText (tr (Txt::EffectsLabel), juce::dontSendNotification);
    effectsLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (effectsLabel);

    eqLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (eqLabel);
    updateEqLabel();

    // Os efeitos ficam no modo Efeitos (F11): Ctrl (Deck A) ou Alt (Deck B) e o numero do efeito.
    const juce::String mod = letter == "A" ? "Ctrl+" : "Alt+";
    const juce::String effectKeys[] = { tr (Txt::EffectsModeKey, mod + "1"),      // Filtro LP
                                        tr (Txt::EffectsModeKey, mod + "3"),      // Eco
                                        tr (Txt::EffectsModeKey, mod + "4"),      // Reverb
                                        tr (Txt::EffectsModeKey, mod + "2"),      // Filtro HP
                                        tr (Txt::EffectsModeKey, mod + "5"),      // Flanger
                                        tr (Txt::EffectsModeKey, mod + "6"),      // Phaser
                                        tr (Txt::EffectsModeKey, mod + "7") };    // Loop Out
    static_assert (DeckEffects::numEffects == 7, "faltou a tecla de um efeito");

    for (int i = 0; i < DeckEffects::numEffects; ++i)
    {
        auto fx = (DeckEffects::Effect) i;
        auto& b = effectButtons[i];
        b.setButtonText (DeckEffects::nameOf (fx) + " " + letter);
        b.setHelpText (hint (tr (Txt::EffectToggleHint), effectKeys[i]));
        b.setToggleable (true);
        b.onClick = [this, fx] { toggleEffect (fx); };
        // So mouse: fora do Tab (quem usa teclado tem o modo Efeitos, F11).
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    // Ordem do Tab dentro do deck.
    loadButton.setExplicitFocusOrder (1);
    playButton.setExplicitFocusOrder (2);
    cueButton.setExplicitFocusOrder (3);
    tempoSlider.setExplicitFocusOrder (4);

    applyPalette (*this, palette);

    // Depois da paleta: o nome do deck fica na cor do deck (e a primeira coisa que quem enxerga
    // procura na tela) e o tempo decorrido fica mais discreto que o nome da faixa.
    titleLabel.setColour (juce::Label::textColourId, palette.accent);
    timeLabel.setColour (juce::Label::textColourId, Tema::nevoa);

    engine.onPlayStateChanged = [this] { playStateChanged(); };
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::LoadTrackInto, name),
                                                   Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [pausa, this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();

        if (file == juce::File())
            return; // cancelado

        if (engine.isPlaying())
        {
            announce (tr (Txt::PlayingCantLoad, name));
            return;
        }

        loadInBackground (file);
    });
}

void DeckPanel::loadInBackground (const juce::File& file)
{
    if (engine.isPlaying())
    {
        announce (tr (Txt::PlayingCantLoad, name));
        return;
    }

    if (DeckEngine::isWarm (file))
    {
        loadFromLibrary (file);
        return;
    }

    pendingLoad = file;
    DeckEngine::warmUp (file, [safe = juce::Component::SafePointer<DeckPanel> (this), file]
    {
        // So carrega se o DJ nao pediu outra faixa nesse meio tempo.
        if (safe != nullptr && safe->pendingLoad == file)
        {
            safe->pendingLoad = juce::File();
            safe->loadFromLibrary (file);
        }
    });
}

void DeckPanel::loadFromLibrary (const juce::File& file)
{
    if (engine.isPlaying())
    {
        announce (tr (Txt::PlayingCantLoad, name));
        return;
    }

    if (loadFile (file))
    {
        juce::String s = tr (Txt::Loaded, name, engine.getTrackName());

        if (Settings::speakDurationOnLoad())
            s << tr (Txt::LoadedDuration, timeForSpeech (engine.getLength()));

        int cues = 0;

        for (int i = 0; i < HotCues::count; ++i)
            if (engine.hasHotCue (i))
                ++cues;

        if (cues == 1)     s << tr (Txt::LoadedOneHotCue);
        else if (cues > 1) s << tr (Txt::LoadedHotCues, cues);

        // O BPM falado e o que a faixa vai tocar, com o tempo do deck ja dentro. Antes era o do
        // grid: com o deck em mais 0,8 por cento, o programa dizia 127 e tocava 128.
        if (Settings::speakBpmNotices())
        {
            if (engine.getBeats().known())
                s << ". " << Beats::bpmText (engine.currentBpm());
            else if (engine.getTags().bpm > 0.0)
                s << ". " << Beats::bpmText (engine.getTags().bpm * (1.0 + tempoPercent() / 100.0));
        }

        if (Settings::speakKeyOnLoad())
            s << keyText();

        announce (s);

        if (onDjLoaded)
            onDjLoaded();
    }
}

void DeckPanel::hotCue (int index, bool erase, bool keyboard)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    
    if (erase)
    {
        // Controladora: "Pad B3 vazio". Teclado (ja no modo Hot Cue): "Apagado 3".
        engine.clearHotCue (index);
        announce (keyboard ? tr (Txt::HotCueErased, index + 1)
                           : tr (Txt::PadEmpty, letter, index + 1));
    }
    else if (! engine.hasHotCue (index))
    {
        // Fala nos dois caminhos. Antes, marcar pela controladora era silencioso, confiando no pad
        // acender - o que nao serve para um DJ cego, que foi quem pediu a mudanca.
        engine.setHotCue (index, engine.getPosition());
        announce (tr (Txt::HotCueSet, index + 1));
        SlowLog::noteHotCue ("Deck " + letter + ", hot cue " + juce::String (index + 1) + " marcado em "
                             + SlowLog::decimal (engine.getHotCue (index), 3) + " s");
    }
    else
    {
        // Pula para o ponto e toca dali, pelo pad ou pelo teclado. Havia uma opcao no Config para o
        // pad nao tocar, desligada de fabrica; o DJ pediu para tirar: em controladora de verdade,
        // pad de hot cue dispara, e ninguem espera o contrario.
        SlowLog::noteHotCue ("Deck " + letter + ", hot cue " + juce::String (index + 1) + " disparado: ponto "
                             + SlowLog::decimal (engine.getHotCue (index), 3) + " s, " + (engine.isPlaying() ? "tocando" : "parado")
                             + ", arquivo " + engine.getFile().getFileExtension().trimCharactersAtStart (".").toUpperCase());
        engine.setPosition (engine.getHotCue (index));
        warnedThirtySeconds = engine.getRemaining() <= 30.0;
        // O ajuste do jog guardado pela trava do Sync continua valendo, como no Play (decisao do DJ,
        // 24/11, teste26): ate a teste25 o hot cue zerava esse ajuste.

        if (! engine.isPlaying())
        {
            userStopped = false;
            engine.play();
            updatePlayButton();
        }
        else if (! engine.isPlaying())
            announce (tr (Txt::HotCueAt, index + 1, timeShort (engine.getHotCue (index))));
    }

    refresh();
}

namespace
{
    /** Quantize: a batida do grid mais perto desta posicao (segundos da faixa). */
    double nearestBeat (const TrackBeats& b, double position)
    {
        const double period = b.period();
        return b.anchor + std::round ((position - b.anchor) / period) * period;
    }

    /** Loop manual com Quantize: o tamanho "musical" mais perto (1, 2, 4, 8, 16 ou 32 batidas).
        Apertou depois de 3 a 6 batidas: 4. De 7 a 12: 8. De 13 a 24: 16. Mais: 32. */
    double musicalBeats (double rawBeats)
    {
        const int n = juce::roundToInt (rawBeats);

        if (n <= 1)  return 1.0;
        if (n == 2)  return 2.0;
        if (n <= 6)  return 4.0;
        if (n <= 12) return 8.0;
        if (n <= 24) return 16.0;
        return 32.0;
    }

    juce::String beatsText (double beats)
    {
        if (std::abs (beats - std::round (beats)) < 0.01)
        {
            const int n = juce::roundToInt (beats);
            return tr (n == 1 ? Txt::BeatOne : Txt::BeatsMany, n);
        }

        return tr (Txt::BeatFraction, juce::String (beats, 2).replaceCharacter ('.', ','));
    }
}

juce::String DeckPanel::loopState() const
{
    auto secs = [] (double s) { return juce::String (s, 2).replaceCharacter ('.', ',') + " s"; };
    const auto& loop = engine.getLoop();
    juce::String s = "pos " + secs (engine.getPosition())
                   + ", inicio pendente " + (pendingLoopIn >= 0.0 ? secs (pendingLoopIn) : juce::String ("-"))
                   + ", loop ";

    if (! loop.hasLoop() && ! loop.isActive())
        s << "nenhum";
    else
        s << secs (loop.loopStart()) << " a " << secs (loop.loopEnd())
          << (loop.isRepeating() ? " repetindo" : loop.isActive() ? " ligado (ainda nao voltou)" : " guardado");

    return s;
}

DeckPanel::LoopLog::LoopLog (DeckPanel& p, const juce::String& a)
    : panel (p), action (a), before (p.loopState()), spokenBefore (announcementCount())
{
}

DeckPanel::LoopLog::~LoopLog()
{
    const auto beats = panel.engine.getBeats();
    juce::String line;
    line << juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") << "  Deck " << panel.letter << "  " << action
         << "  | antes: " << before << "  | depois: " << panel.loopState()
         << "  | falou: " << (announcementCount() != spokenBefore ? lastAnnouncement() : juce::String ("(nada)"))
         << "  | quantize " << (Settings::loopQuantize() ? "sim" : "nao")
         << ", BPM " << (beats.known() ? juce::String (beats.bpm, 1) : juce::String ("?"))
         << ", falar loop in/out " << (Settings::speakLoopInOut() ? "sim" : "NAO")
         << ", tocando " << (panel.engine.isPlaying() ? "sim" : "nao") << "\r\n";

    auto f = Settings::dataFolder().getChildFile ("loops.txt");

    if (f.getSize() > 300 * 1024)
        f.deleteFile();     // nao deixa crescer sem fim

    f.appendText (line, false, false, nullptr);
}

void DeckPanel::loopIn()
{
    LoopLog log (*this, "LOOP IN");

    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    auto& loop = engine.getLoop();

    if (loop.isActive())
        loop.exit();

    pendingLoopIn = engine.getPosition();

    // Quantize: o Loop In cai em cima da batida mais perto.
    if (Settings::loopQuantize() && engine.getBeats().known())
        pendingLoopIn = juce::jmax (0.0, nearestBeat (engine.getBeats(), pendingLoopIn));

    if (Settings::speakLoopInOut())
        announce (tr (Txt::LoopIn, letter));
}

void DeckPanel::loopOut()
{
    LoopLog log (*this, "LOOP OUT");
    if (! engine.isLoaded())
        return;

    if (pendingLoopIn < 0.0)
    {
        if (engine.getLoop().isActive())
            announce (tr (Txt::LoopAlreadyOn, letter));
        else
            announce (tr (Txt::MarkLoopInFirst, letter));
        return;
    }

    const double length = engine.getPosition() - pendingLoopIn;

    if (length < 0.05)
    {
        announce (tr (Txt::LoopTooShort, letter));
        return;
    }

    if (length > DeckLoop::maxSeconds)
    {
        announce (tr (Txt::LoopTooLongAgain, letter));
        pendingLoopIn = -1.0;
        return;
    }

    // Quantize: o loop tem sempre um numero inteiro de batidas (o fim cai na batida mais perto).
    if (Settings::loopQuantize() && engine.getBeats().known())
    {
        const double period = engine.getBeats().period();
        const double beats = musicalBeats (length / period);
        const double end = pendingLoopIn + beats * period;
        const double now = engine.getPosition();

        // Se o fim ja passou (apertou um pouco depois da batida, ou a leitura demorou), o DeckLoop
        // comeca a repetir na hora, no ponto certo da batida.
        juce::ignoreUnused (now);

        if (engine.getLoop().activate (pendingLoopIn, end, false, false))
        {
            if (Settings::speakLoopInOut())
                announce (tr (Txt::LoopSize, letter, beatsText (beats)));
        }
        else
            announce (tr (Txt::LoopFailed));

        pendingLoopIn = -1.0;
        refresh();
        return;
    }

    if (engine.getLoop().activate (pendingLoopIn, engine.getPosition(), true, false))
    {
        if (Settings::speakLoopInOut())
            announce (tr (Txt::LoopSize, letter, secondsText (length)));
    }
    else
        announce (tr (Txt::LoopFailed));

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::reloopExit()
{
    LoopLog log (*this, "RELOOP/EXIT");
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (loop.isActive())
    {
        loop.exit();
        announce (tr (Txt::LoopOff, letter));
    }
    else if (loop.reloop())
    {
        announce (tr (Txt::Reloop, letter));
    }
    else
    {
        announce (tr (Txt::NoLoopStored, letter));
    }

    refresh();
}

void DeckPanel::reloopAndStop()
{
    LoopLog log (*this, "SHIFT + RELOOP");
    if (! engine.isLoaded())
        return;

    if (! engine.getLoop().hasLoop())
    {
        announce (tr (Txt::NoLoopStored, letter));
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
    announce (tr (Txt::ReloopStopped, letter));
    refresh();
}

void DeckPanel::loopResize (double factor)
{
    LoopLog log (*this, factor < 1.0 ? "LOOP PELA METADE" : "LOOP EM DOBRO");
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (! loop.hasLoop())
    {
        announce (tr (Txt::NoLoop, letter));
        return;
    }

    // Com o Quantize, o tamanho em batidas ("Loop A, 32 batidas"); sem ele, em segundos.
    auto sizeText = [this, &loop]
    {
        if (Settings::loopQuantize() && engine.getBeats().known())
            return beatsText (std::round (loop.length() / engine.getBeats().period() * 4.0) / 4.0);

        return secondsText (loop.length());
    };

    if (loop.resize (factor))
        announce (tr (Txt::LoopSize, letter, sizeText()));
    else
        announce (tr (Txt::LoopLimit, letter, sizeText()));

    refresh();
}

void DeckPanel::autoLoop (double seconds)
{
    LoopLog log (*this, "PAD DE LOOP " + juce::String (seconds, 2));
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    auto& loop = engine.getLoop();
    const bool quantized = Settings::loopQuantize() && engine.getBeats().known();
    const double length = quantized ? seconds * engine.getBeats().period() : seconds;   // com Quantize, o valor e em batidas

    // O mesmo pad de novo, com o loop ligado: sai do loop.
    if (loop.isActive() && std::abs (loop.length() - length) < 0.01)
    {
        loop.exit();
        announce (tr (Txt::LoopOff, letter));
        return;
    }

    const double now = engine.getPosition();
    const double start = quantized ? juce::jmax (0.0, nearestBeat (engine.getBeats(), now)) : now;
    const double end = start + length;

    // Ja repetindo outro loop: o novo comeca daqui mesmo e volta na hora certa.
    // Com Quantize, o loop comeca na batida mais perto; se o fim ja passou, volta para o inicio na hora.
    // Loop pelos pads: o som ja mostra o loop, nao precisa falar o tamanho.
    if (! loop.activate (start, end, false, loop.isRepeating()))
        announce (tr (Txt::LoopFailed));
    else if (quantized)
        announce (tr (Txt::LoopSize, letter, beatsText (seconds)));     // em segundos, o som ja basta (pedido do DJ)

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::beatLoop (double beats)
{
    LoopLog log (*this, "TECLADO, LOOP " + juce::String (beats, 2) + " BATIDAS");

    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (! engine.getBeats().known())
    {
        announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    auto& loop = engine.getLoop();
    const double length = beats * engine.getBeats().period();

    // A mesma tecla de novo, com o loop ligado: sai do loop.
    if (loop.isActive() && std::abs (loop.length() - length) < 0.01)
    {
        loop.exit();
        announce (tr (Txt::LoopOff, letter));
        return;
    }

    if (length > DeckLoop::maxSeconds)
    {
        announce (tr (Txt::LoopTooLong, letter));
        return;
    }

    const double now = engine.getPosition();
    const double start = Settings::loopQuantize() ? juce::jmax (0.0, nearestBeat (engine.getBeats(), now)) : now;

    if (loop.activate (start, start + length, false, loop.isRepeating()))
        announce (tr (Txt::LoopSize, letter, beatsText (beats)));
    else
        announce (tr (Txt::LoopFailed));

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::loopInOut()
{
    if (pendingLoopIn >= 0.0)
        loopOut();
    else
        loopIn();
}

void DeckPanel::reloopOnly()
{
    LoopLog log (*this, "TECLADO, RELOOP");

    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    auto& loop = engine.getLoop();

    if (! loop.hasLoop())
        announce (tr (Txt::NoLoopStored, letter));
    else if (loop.reloop())
        announce (tr (Txt::Reloop, letter));

    refresh();
}

void DeckPanel::exitLoop()
{
    LoopLog log (*this, "TECLADO, SAIR DO LOOP");

    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    pendingLoopIn = -1.0;

    if (engine.getLoop().isActive())
    {
        engine.getLoop().exit();
        announce (tr (Txt::LoopOff, letter));
    }
    else
        announce (tr (Txt::NoLoopOn, letter));

    refresh();
}

//==============================================================================
// BPM, tap, metronomo e sync
//==============================================================================
double DeckPanel::outputLatencySeconds = 0.0;

juce::String DeckPanel::keyText() const
{
    // Tom da tag do arquivo (ou estimado pelo som): ". Tom Lá menor, 8A"
    const auto key = engine.getKey();

    if (key.isEmpty())
        return {};

    const auto spoken = Tags::keyForSpeech (key);
    return ". " + tr (Txt::KeySpoken, spoken.isNotEmpty() ? spoken : key);
}

void DeckPanel::speakBpm()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const auto b = engine.getBeats();

    if (! b.known())
    {
        announce (tr (Txt::BpmUnknown));
        return;
    }

    // A e B: so o valor (o DJ ja sabe de qual deck pediu).
    juce::String s = Beats::bpmText (engine.currentBpm());

    if (std::abs (engine.getPlayRatio() - 1.0) > 0.0005)
        s << tr (Txt::BpmOriginal, Beats::bpmText (b.bpm));

    // So o numero (decisao do DJ, 24/11, teste27): sem "ajustado por voce" nem "da tag do arquivo".
    // O "ajustado por voce" mentia: qualquer ajuste fino do grid (Ctrl/Alt+setas, o 1 do compasso)
    // marcava a faixa para sempre, mesmo com o BPM vindo da analise.
    s << keyText();
    announce (s);
}

void DeckPanel::tap()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const double now = juce::Time::getMillisecondCounterHiRes();

    // Mais de 2 segundos sem bater: comeca de novo.
    if (! tapTimes.isEmpty() && now - tapTimes.getLast() > 2000.0)
        clearTaps();

    // Barra de espaco segurada (o Windows repete a tecla a cada 30 ms): nao e batida. Mais de 300 BPM
    // nao existe na pista; antes, segurar o espaco dava milhares de BPM e o metronomo virava um bip.
    if (! tapTimes.isEmpty() && now - tapTimes.getLast() < 200.0)
        return;

    tapTimes.add (now);
    // Onde a faixa estava quando o DJ ouviu a batida (o som chega no fone um pouco depois de sair do programa).
    tapPositions.add (engine.getPosition() - outputLatencySeconds * engine.getPlayRatio());

    // O DJ bate quanto quiser: quanto mais batidas, mais preciso fica (ate as ultimas 64).
    while (tapTimes.size() > 64)
    {
        tapTimes.remove (0);
        tapPositions.remove (0);
    }

    if (tapTimes.size() < 4)
        return;     // precisa de pelo menos 4 batidas

    // BPM que o DJ ouviu, convertido para o BPM original da faixa.
    const double interval = (tapTimes.getLast() - tapTimes.getFirst()) / (tapTimes.size() - 1);
    const double heard = 60000.0 / interval;

    if (heard < 40.0 || heard > 300.0)
        return;

    TrackBeats b = engine.getBeats();
    b.bpm = heard / engine.getPlayRatio();
    b.fromTap = true;

    // As batidas sao onde o DJ bateu (so faz sentido com a faixa tocando):
    // media "circular" das posicoes, para errar o minimo.
    if (engine.isPlaying())
    {
        const double period = b.period();
        double sx = 0.0, sy = 0.0;

        for (auto p : tapPositions)
        {
            const double angle = juce::MathConstants<double>::twoPi * std::fmod (p, period) / period;
            sx += std::cos (angle);
            sy += std::sin (angle);
        }

        double phase = std::atan2 (sy, sx) / juce::MathConstants<double>::twoPi;
        b.anchor = (phase < 0.0 ? phase + 1.0 : phase) * period;
    }

    engine.setBeats (b);
    SlowLog::noteGrid (letter == "A" ? 0 : 1, "tap, " + juce::String (tapTimes.size()) + " batidas: BPM "
                       + SlowLog::decimal (b.bpm, 2) + " (" + engine.getFile().getFileName() + ")");
    engine.setMetronome (true);
    gridShiftMs = 0.0;

    // Sem aviso falado (como no MallMuzik): o metronomo no fone ja mostra o resultado.
}

void DeckPanel::scaleBpm (double factor)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        if (Settings::speakBpmNotices())
            announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    const double antes = b.bpm;
    b.bpm *= factor;
    b.fromTap = true;
    engine.setBeats (b);
    SlowLog::noteGrid (letter == "A" ? 0 : 1, juce::String (factor > 1.0 ? "dobro" : "metade") + " do BPM: de "
                       + SlowLog::decimal (antes, 2) + " para " + SlowLog::decimal (b.bpm, 2) + " (" + engine.getFile().getFileName() + ")");
    announce (tr (factor > 1.0 ? Txt::BpmDouble : Txt::BpmHalf, letter, Beats::bpmText (engine.currentBpm())));
}

void DeckPanel::shiftDownbeat (int beatsToMove)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    // As batidas ficam no mesmo lugar; muda so qual delas e o 1 do compasso.
    b.anchor += beatsToMove * b.period();
    b.fromTap = true;
    engine.setBeats (b);
    SlowLog::noteGrid (letter == "A" ? 0 : 1, juce::String ("o 1 do compasso ") + (beatsToMove < 0 ? "uma batida antes" : "uma batida depois")
                       + ", BPM continua " + SlowLog::decimal (b.bpm, 2) + " (" + engine.getFile().getFileName() + ")");
    refresh();
    announce (tr (beatsToMove < 0 ? Txt::DownbeatEarlier : Txt::DownbeatLater, letter));
}

void DeckPanel::downbeatHere()
{
    auto b = engine.getBeats();

    if (! engine.isLoaded() || ! b.known())
    {
        announce (tr (engine.isLoaded() ? Txt::BpmUnknownDeck : Txt::Empty, name));
        return;
    }

    // Tocando, o DJ aperta quando ouve a batida: desconta o atraso da placa (como no tap).
    double here = engine.getPosition();

    if (engine.isPlaying())
        here = juce::jmax (0.0, here - outputLatencySeconds * engine.getPlayRatio());

    b.anchor = here;
    b.fromTap = true;
    engine.setBeats (b);
    SlowLog::noteGrid (letter == "A" ? 0 : 1, "o 1 do compasso aqui (" + SlowLog::decimal (here, 3) + " s), BPM continua "
                       + SlowLog::decimal (b.bpm, 2) + " (" + engine.getFile().getFileName() + ")");
    gridShiftMs = 0.0;
    refresh();
    announce (tr (Txt::DownbeatHere, letter));
}

void DeckPanel::speakGridPosition()
{
    const auto b = engine.getBeats();

    if (! engine.isLoaded() || ! b.known())
    {
        announce (tr (engine.isLoaded() ? Txt::BpmUnknownDeck : Txt::Empty, name));
        return;
    }

    const auto p = GridView::positionOf (b, engine.getPosition());

    if (p.bar < 1)
        announce (tr (Txt::BeforeFirstBar, letter));
    else
        announce (tr (Txt::BarAndBeat, p.bar, p.beatInBar));
}

void DeckPanel::nudgeGrid (double milliseconds)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        if (Settings::speakBpmNotices())
            announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    // Move todas as batidas juntas (o metronomo acompanha na hora).
    b.anchor += milliseconds / 1000.0;
    b.fromTap = true;
    engine.setBeats (b);
    gridShiftMs += milliseconds;
    SlowLog::noteGrid (letter == "A" ? 0 : 1, "ajuste fino de " + SlowLog::decimal (milliseconds, 0) + " ms (total "
                       + SlowLog::decimal (gridShiftMs, 0) + " ms), BPM continua " + SlowLog::decimal (b.bpm, 2)
                       + " (" + engine.getFile().getFileName() + ")");

    const int total = juce::roundToInt (gridShiftMs);
    if (total == 0)
        announce (tr (Txt::GridBack, letter));
    else
        announce (tr (total < 0 ? Txt::GridEarlier : Txt::GridLater, letter, std::abs (total)));
}

void DeckPanel::toggleMetronome (bool hasHeadphoneOutput)
{
    if (! engine.getBeats().known())
    {
        if (Settings::speakBpmNotices())
            announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    const bool on = ! engine.isMetronomeOn();
    engine.setMetronome (on);

    juce::String s = tr (on ? Txt::MetronomeOn : Txt::MetronomeOff, letter);

    if (on && ! hasHeadphoneOutput)
        s << tr (Txt::MetronomeNoPhones);

    announce (s);
}

void DeckPanel::syncTo (const DeckEngine& other, const juce::String& otherLetter)
{
    glideStartMs = -1.0;
    const auto mine = engine.getBeats();

    if (! engine.isLoaded() || ! mine.known())
    {
        if (Settings::speakBpmNotices())
            announce (tr (Txt::BpmUnknownDeck, name));
        return;
    }

    if (! other.isLoaded() || ! other.getBeats().known())
    {
        announce (tr (Txt::OtherNoBpm, otherLetter));
        return;
    }

    const double before = engine.currentBpm();
    double target = other.currentBpm();

    // Se a diferenca for grande, tenta o dobro ou a metade (128 com 64, por exemplo).
    auto percentFor = [&mine] (double t) { return (t / mine.bpm - 1.0) * 100.0; };

    for (double f : { 2.0, 0.5 })
        if (std::abs (percentFor (target)) > 8.0 && std::abs (percentFor (target * f)) < std::abs (percentFor (target)))
            target *= f;

    const double pct = percentFor (target);
    setSliderQuietly (tempoSlider, juce::jlimit (-8.0, 8.0, pct));

    // Batidas alinhadas: os bumbos das duas faixas caem juntos.
    const double scale = other.currentBpm() > 0.0 ? target / other.currentBpm() : 1.0;   // 2 = esta faixa no dobro do BPM da outra
    alignBeatsWith (other, scale);

    // Parado: o encaixe e refeito na hora do Play (o melhor jeito: Sync antes de soltar a faixa).
    syncArmedWith = engine.isPlaying() ? nullptr : &other;
    syncArmedScale = scale;

    // E fica travado: segue o tempo do outro e mantem as batidas juntas (as faixas nao se desencontram
    // com o tempo, mesmo com um grid um pouquinho diferente da musica).
    if (std::abs (pct) <= 8.0)
        startSyncLock (other, scale);
    else
        lockWith = nullptr;

    // So "Sync A, On": o DJ pediu para nao falar de que BPM foi para qual (o F2 ou o modo BPM dizem).
    juce::ignoreUnused (before);
    juce::String s = tr (Txt::SyncResult, letter);

    if (std::abs (pct) > 8.0)
        s << tr (Txt::SyncAtLimit);

    announce (s);
}

double DeckPanel::beatPhaseOffset (const DeckEngine& other, double scale) const
{
    return beatPhaseOffsetAt (engine.getPosition(), other, other.getPosition(), scale);
}

double DeckPanel::beatPhaseOffsetAt (double myPos, const DeckEngine& other, double theirPos, double scale) const
{
    // Em que ponto da batida cada faixa esta (0 = em cima da batida, 0,5 = no meio).
    auto frac = [] (double x) { return x - std::floor (x); };
    const auto mine = engine.getBeats();
    const auto theirs = other.getBeats();
    const double theirBeats = (theirPos - theirs.anchor) / theirs.period();
    const double theirPhase = frac (theirBeats * scale);
    const double myPhase = frac ((myPos - mine.anchor) / mine.period());

    // Diferenca mais curta, entre -meia e +meia batida, em segundos desta faixa.
    double diff = theirPhase - myPhase;

    if (diff >= 0.5)  diff -= 1.0;
    if (diff < -0.5)  diff += 1.0;

    return diff * mine.period();
}

void DeckPanel::alignBeatsWith (const DeckEngine& other, double scale, double wantedOffset, bool keepKick,
                                double measuredPhase)
{
    if (! engine.getBeats().known() || ! other.getBeats().known() || ! other.isLoaded())
        return;

    // A trava do Sync ja mediu a fase com as posicoes anotadas juntas pela placa: usa essa medida.
    double offset = (std::isnan (measuredPhase) ? beatPhaseOffset (other, scale) : measuredPhase) - wantedOffset;
    const double periodo = engine.getBeats().period();
    const bool tocando = engine.isPlaying(), noAr = engine.isOnAir();

    // O encaixe nunca anda para frente no ponto onde o DJ deixou a agulha: com o deck parado, ou no
    // Play a partir do cue com o deck so no fone. Andar para frente passa por cima do som que esta
    // debaixo da agulha: cueado no primeiro kick, o Play comia o kick e a faixa entrava no meio do
    // primeiro compasso. Recuando o resto da batida, o kick sobrevive e cai em cima da batida do outro
    // deck, com aquele instantinho antes - que e exatamente o que o DJ faz na mao.
    //
    // Essa regra e so do disparo (keepKick vem do Play). Ate a teste23 ela valia tambem para a trava
    // do Sync com o deck tocando no fone, e transformava um avanco pequeno num recuo de quase uma
    // batida: +70,6 ms viravam -418,2 ms, e o DJ ouvia no fone a musica voltar um pedaco (diagnostico
    // de 23/11, 11:35). Decisao do DJ: a pre-escuta e tratada como se estivesse no ar.
    const bool doDisparo = ! tocando || (keepKick && ! noAr);

    if (doDisparo && offset > 0.0 && periodo > 0.0)
        offset -= periodo;

    // Parado, ou no Play do cue so no fone: ja vai para o ponto certo, na hora (o Play ja tentou
    // alcancar aos poucos antes de chegar aqui). Tocando (no ar ou so no fone): alcanca aos poucos,
    // esticando o andamento, e so pula se estiver longe demais - pelo caminho mais curto.
    if (doDisparo || ! engine.startCatchUp (offset))
    {
        SlowLog::noteSync (letter == "A" ? 0 : 1, "salto de " + SlowLog::decimal (offset * 1000.0, 1) + " ms ("
                           + (! tocando ? "deck parado" : doDisparo ? "Play do cue, so no fone"
                                                                    : "longe demais para alcancar aos poucos") + ")");
        double target = engine.getPosition() + offset;

        // Recuar cairia antes do comeco do arquivo: ai nao ha alternativa, vai para frente.
        if (target < 0.0)
            target += periodo;

        engine.setPosition (target);
        refresh();
    }
    else
    {
        SlowLog::noteSync (letter == "A" ? 0 : 1, "alcance aos poucos de " + SlowLog::decimal (offset * 1000.0, 1) + " ms"
                           + (noAr ? "" : " (so no fone)"));
    }
}

void DeckPanel::jump (double seconds)
{
    if (! engine.isLoaded())
        return;

    // Quantize: o Beat Jump e em batidas (1, 2, 4, 8...), e nao em segundos.
    const bool inBeats = Settings::loopQuantize() && engine.getBeats().known();
    const double amount = seconds;
    const juce::String amountText = tr (amount >= 0.0 ? Txt::JumpForward : Txt::JumpBack,
                                         inBeats ? beatsText (std::abs (amount)) : secondsText (std::abs (amount)));

    if (inBeats)
        seconds *= engine.getBeats().period();

    engine.setPosition (engine.getPosition() + seconds);

    if (engine.getRemaining() > 31.0)
        warnedThirtySeconds = false;

    refresh();

    // Parado: diz so quanto pulou ("Mais 8 batidas"). Tocando, o som ja mostra.
    if (! engine.isPlaying())
        announce (amountText);
}

juce::String DeckPanel::setTrimFromController (double value01)
{
    return tr (Txt::TrimValue, letter, engine.setTrimKnob (value01));
}

void DeckPanel::setEffect (DeckEffects::Effect fx, bool on)
{
    if (fx == DeckEffects::loopOut && on && ! engine.getEffects().isOn (fx) && ! startLoopOut())
        return;

    if (engine.getEffects().isOn (fx) != on)
        engine.getEffects().toggle (fx);

    if (fx == DeckEffects::loopOut && ! on)
        engine.getLoop().exit();

    updateEffectButtons();
}

bool DeckPanel::startLoopOut()
{
    // So faz sentido com a musica tocando: loop de 1 batida onde esta, e o som some em 6 batidas.
    if (! engine.isLoaded() || ! engine.isPlaying())
    {
        announce (tr (Txt::Stopped, name));
        return false;
    }

    const auto& beats = engine.getBeats();
    const double beat = beats.known() ? beats.period() : 0.5;
    const double now = engine.getPosition();
    const double start = beats.known() && Settings::loopQuantize() ? juce::jmax (0.0, nearestBeat (beats, now)) : now;
    auto& loop = engine.getLoop();

    if (! loop.activate (start, start + beat, false, loop.isRepeating()))
    {
        announce (tr (Txt::LoopFailed));
        return false;
    }

    engine.getEffects().setLoopOutSeconds (beat * 6.0 / juce::jmax (0.1, engine.getPlayRatio()));
    pendingLoopIn = -1.0;
    return true;
}

void DeckPanel::finishLoopOut()
{
    // O fade chegou ao silencio: para o deck, sai do loop e desliga o efeito (o volume volta sozinho).
    engine.getLoop().exit();
    userStopped = true;
    engine.stop();
    // O volume do efeito volta ao normal ao desligar: sem isto, o que sobrou no leitor, no Key Lock e
    // no eco escapava em volume cheio logo depois (a "sobrinha de musica" no fim do Loop Out).
    engine.getEffects().silenceAfterStop();
    engine.getEffects().setOn (DeckEffects::loopOut, false);
    updatePlayButton();
    updateEffectButtons();

    if (onUserStop)
        onUserStop();
}

bool DeckPanel::loadFile (const juce::File& file)
{
    const SlowLog::Scope slow ("carregar a faixa no " + name);
    {
        syncArmedWith = nullptr;     // faixa nova: o Sync de antes nao vale mais

        if (! engine.load (file))
        {
            announce (tr (Txt::CantOpenFile, file.getFileName()));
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
        // A agulha vai para onde o som comeca (pula o silencio do inicio da faixa).
        audioStart = 0.0;

        if (Settings::startAtSound())
        {
            const double start = DeckEngine::findAudioStart (engine.getFormatManager(), file);

            if (start > 0.0)
            {
                audioStart = start;     // guardado: o "ir para o inicio" tambem usa
                engine.setPosition (start);
                engine.setCuePoint (start);
            }
        }

        warnedThirtySeconds = false;
        gridShiftMs = 0.0;
        clearTaps();
        updatePlayButton();
        refresh();

        // Ganho automatico: o volume medio da faixa (LUFS), guardado ou medido sem travar nada.
        {
            Loudness::Result r;

            if (Loudness::cached (file, r))
                engine.setAutoGainDb (Loudness::gainDbFor (r));
            else
            {
                engine.setAutoGainDb (0.0);
                juce::Component::SafePointer<DeckPanel> safe (this);

                Loudness::analyse (file, [safe, file] (Loudness::Result result)
                {
                    if (safe != nullptr && safe->engine.getFile() == file)
                        safe->engine.setAutoGainDb (Loudness::gainDbFor (result));
                });
            }
        }

        // Tom: sem tag (e sem analise guardada), estima pelo som, sem travar nada.
        if (engine.getKey().isEmpty())
        {
            juce::Component::SafePointer<DeckPanel> safe (this);

            KeyDetect::analyse (file, [safe, file] (juce::String key)
            {
                if (safe == nullptr || safe->engine.getFile() != file || key.isEmpty())
                    return;

                safe->engine.setDetectedKey (key);

                if (Settings::speakKeyOnLoad())
                    announce (safe->name + ":" + safe->keyText().fromFirstOccurrenceOf (".", false, false), false);
            });
        }

        applyTempoOnLoad();

        // Diagnostico (teste27): a faixa chegou com um grid que um dia foi mexido pelo DJ (ou por uma
        // tecla escapada). Fica anotado para descobrir de onde vem essa marca.
        if (engine.getBeats().known() && engine.getBeats().fromTap)
            SlowLog::noteGrid (letter == "A" ? 0 : 1, "carregada com grid mexido antes (guardado): BPM "
                               + SlowLog::decimal (engine.getBeats().bpm, 2) + " (" + file.getFileName() + ")");

        // BPM e grid: se a faixa ainda nao foi analisada, analisa sem travar nada.
        // Com BPM na tag do arquivo, a analise so procura onde caem as batidas (o BPM e o da tag).
        if (! engine.getBeats().known())
        {
            const double tagBpm = engine.getTags().bpm;
            juce::Component::SafePointer<DeckPanel> safe (this);

            Beats::analyse (file, tagBpm, [safe, file, tagBpm] (TrackBeats result)
            {
                if (safe == nullptr || safe->engine.getFile() != file || safe->engine.getBeats().known())
                    return;

                if (! result.known())
                {
                    if (tagBpm <= 0.0 && Settings::speakBpmNotices())
                        announce (tr (Txt::BpmFailed, safe->name), false);
                    return;
                }

                safe->engine.setBeats (result);

                // O grid so ficou conhecido agora: e so agora que da para igualar ao outro deck.
                if (safe->tempoOnLoadPending)
                    safe->applyTempoOnLoad();

                // O BPM da tag ja foi falado ao carregar; o da analise e falado agora (se o aviso
                // estiver ligado). Vai o BPM que a faixa vai tocar de verdade, com o tempo do deck
                // dentro: dizer o do grid, com o deck em mais 0,8 por cento, era mentir por 1 BPM.
                if (tagBpm <= 0.0 && Settings::speakBpmNotices())
                    announce (tr (Txt::DeckBpm, safe->name, Beats::bpmText (safe->engine.currentBpm())), false);
            });
        }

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
    // Cue seguro (tocando a partir do cue): Play faz a musica continuar ao soltar o Cue.
    if (cuePreviewing)
    {
        playDuringPreview = true;
        updatePlayButton();
        return;
    }

    if (! engine.isLoaded())
    {
        announce (tr (Txt::EmptyLoadFirst, name));
        updatePlayButton();
        return;
    }

    if (engine.isPlaying())
    {
        userStopped = true;
        engine.stop();
        // Pausa sem aviso falado: o proprio som parando ja diz tudo.

        if (onUserStop)
            onUserStop();
    }
    else
    {
        userStopped = false;

        // Play a partir do cue com a trava do Sync: o ajuste fino que o DJ fez no jog continua valendo
        // (decisao do DJ, 24/11, teste26). Nas faixas de vinil o grid pode ficar uns milissegundos fora
        // do bumbo, e esse ajuste e a correcao que o ouvido dele fez: zerado a cada Play (como foi de
        // 23/11 ate a teste25), cada entrada saia fora de novo e o DJ corrigia no jog outra vez.
        const DeckEngine* with = syncArmedWith != nullptr ? syncArmedWith : lockWith;
        const double scale = syncArmedWith != nullptr ? syncArmedScale : lockScale;

        if (with != nullptr && with->isPlaying() && engine.getBeats().known() && with->getBeats().known())
        {
            // Com a trava do Sync, o Play respeita a fase que o DJ escolheu no jog.
            const double querida = with == lockWith ? lockOffset : 0.0;
            const double offset = beatPhaseOffset (*with, scale) - querida;
            const int deck = letter == "A" ? 0 : 1;

            // Play no tempo certo (Quantize do Play, teste26, decisao do DJ em 24/11): o erro da mao,
            // ate 100 ms, e acertado na hora. Apertou antes da batida: a musica espera aqueles
            // milissegundos e o bumbo sai junto com o do outro deck. Apertou depois: a agulha avanca
            // aqueles milissegundos (come esse pedacinho do comeco do bumbo). Mais longe que isso: a
            // musica sai na hora e o encaixe vem aos poucos, como ate a teste25.
            if (std::abs (offset) <= 0.100)
            {
                if (offset < 0.0)
                {
                    const double ratio = juce::jmax (0.01, engine.getTempoRatio());
                    engine.playAfter (-offset / ratio);
                    SlowLog::noteSync (deck, "no Play, tempo certo: esperou " + SlowLog::decimal (-offset * 1000.0, 1)
                                       + " ms pela batida do outro deck");
                }
                else
                {
                    if (offset >= 0.0005)
                        engine.setPosition (engine.getPosition() + offset);

                    engine.play();
                    SlowLog::noteSync (deck, "no Play, tempo certo: avancou " + SlowLog::decimal (offset * 1000.0, 1)
                                       + " ms para alcancar a batida do outro deck");
                }
            }
            else
            {
                // A musica sai na hora, do ponto onde o DJ deixou (o cue), e o encaixe vem logo depois,
                // aos poucos, como o DJ faria empurrando o prato; so pula se estiver longe demais.
                engine.play();     // o som ja diz que tocou

                if (! engine.startCatchUp (offset))
                    alignBeatsWith (*with, scale, querida, true);   // Play do cue: nao come o kick
                else
                    SlowLog::noteSync (deck, "no Play, alcance aos poucos de " + SlowLog::decimal (offset * 1000.0, 1) + " ms");
            }
        }
        else if (! playInTimeWithFollower())
        {
            engine.play();     // sem Sync: a musica sai na hora, do ponto onde o DJ deixou
        }

        syncArmedWith = nullptr;
        lockJumpPos = -1.0;
        lockTheirPos = -1.0;
        lockClockMs = -1.0;
        lockDoubt = 0.0;
    }

    updatePlayButton();
}

bool DeckPanel::playInTimeWithFollower()
{
    // Play do deck que MANDA, com o outro deck tocando travado neste pelo Sync (decisao do DJ, 24/11,
    // teste28, alternativa A). Ate a teste27, o Play deste deck saia na hora e quem acertava era o
    // outro: no diagnostico das 15:59 o deck que segue ficava 47 a 55 ms fora a cada Play do cue e
    // encaixava aos poucos, com empurroes de ate 6% de velocidade - e ele estava no ar. Agora e o Play
    // deste deck que sai no tempo das batidas do outro, com a mesma regra do Play com Sync: ate 100 ms,
    // cedo a musica espera, tarde a agulha avanca. O deck que segue nao e mexido.
    if (outroPainel == nullptr || outroPainel->lockWith != &engine)
        return false;

    auto& seguidor = *outroPainel;
    const auto& outro = seguidor.engine;

    if (! outro.isPlaying() || outro.isStartPending() || ! engine.getBeats().known() || ! outro.getBeats().known())
        return false;

    // Uma correcao em curso no outro deck mirava a fase de antes: ele fica onde esta, e este se acerta nele.
    seguidor.engine.stopCatchUp();

    // A fase do outro em relacao a este, menos a que o DJ escolheu no jog: e o que ele teria de andar
    // (em segundos da faixa dele). Este anda o mesmo tanto ao contrario, em batidas.
    const double erro = seguidor.beatPhaseOffset (engine, seguidor.lockScale) - seguidor.lockOffset;
    const double periodoDele = outro.getBeats().period();
    const double escala = seguidor.lockScale > 0.0 ? seguidor.lockScale : 1.0;
    const double offset = -(erro / periodoDele) / escala * engine.getBeats().period();
    const int deck = letter == "A" ? 0 : 1;

    // A trava do outro recomeca as conferidas do zero (as posicoes de antes do Play nao valem mais).
    seguidor.lockJumpPos = -1.0;
    seguidor.lockTheirPos = -1.0;
    seguidor.lockClockMs = -1.0;
    seguidor.lockDoubt = 0.0;

    if (std::abs (offset) > 0.100)
    {
        // Mais longe que isso: a musica sai na hora e a trava do outro encaixa, como antes.
        SlowLog::noteSync (deck, "no Play do deck que manda: " + SlowLog::decimal (offset * 1000.0, 1)
                           + " ms fora das batidas do outro, mais que 100 ms: saiu na hora e o outro encaixa");
        return false;
    }

    if (offset < 0.0)
    {
        const double ratio = juce::jmax (0.01, engine.getTempoRatio());
        engine.playAfter (-offset / ratio);
        SlowLog::noteSync (deck, "no Play do deck que manda, tempo certo: esperou " + SlowLog::decimal (-offset * 1000.0, 1)
                           + " ms pela batida do outro deck (o outro nao foi mexido)");
    }
    else
    {
        if (offset >= 0.0005)
            engine.setPosition (engine.getPosition() + offset);

        engine.play();
        SlowLog::noteSync (deck, "no Play do deck que manda, tempo certo: avancou " + SlowLog::decimal (offset * 1000.0, 1)
                           + " ms para alcancar a batida do outro deck (o outro nao foi mexido)");
    }

    return true;
}

void DeckPanel::cue()
{
    // Como num CDJ:
    // - tocando: volta para o ponto de cue e pausa;
    // - pausado fora do ponto de cue: marca o cue ali;
    // - pausado: enquanto o Cue estiver apertado, toca a partir do cue; ao soltar, volta e pausa
    //   (apertando Play durante isso, a musica continua tocando ao soltar o Cue).
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (cuePreviewing)
        return;     // tecla segurada: o teclado repete, mas e o mesmo toque

    if (engine.isPlaying() && automixing && ! Settings::autoCafCueStops())
    {
        // Opcao da secao Auto-CAF: o Cue nao para a musica durante a mixagem automatica.
        announce (tr (Txt::CueBlocked, letter));
        return;
    }

    if (engine.isPlaying())
    {
        userStopped = true;
        engine.stop();
        engine.setPosition (engine.getCuePoint());

        if (onUserStop)
            onUserStop();
    }
    else
    {
        // Girando o jog (som arrastado): o Cue encerra o arraste e marca o ponto onde o som esta.
        if (engine.isScrubbing())
            engine.setPosition (engine.getPosition());

        // A faixa terminou: o Cue nao marca o fim da faixa como ponto de cue; volta ao cue.
        if (engine.hasFinished())
        {
            if (engine.getCuePoint() >= engine.getLength() - 1.0)
                engine.setCuePoint (engine.restartPoint());

            engine.setPosition (engine.getCuePoint());
        }
        else if (std::abs (engine.getPosition() - engine.getCuePoint()) > 0.01)
            engine.setCuePoint (engine.getPosition());
        else
            engine.setPosition (engine.getCuePoint());

        cuePreviewing = true;
        playDuringPreview = false;
        userStopped = false;
        engine.play();
    }

    updatePlayButton();
    refresh();
}

void DeckPanel::cueReleased()
{
    if (! cuePreviewing)
        return;

    cuePreviewing = false;

    // Play apertado enquanto o Cue estava seguro: a musica segue.
    if (playDuringPreview)
    {
        playDuringPreview = false;
        return;
    }

    userStopped = true;
    engine.stop();
    engine.setPosition (engine.getCuePoint());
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
    glideStartMs = -1.0;     // mexer no tempo cancela a volta do sync
    setSliderQuietly (tempoSlider, tempoSlider.getValue() + deltaPercent);
    announce (tempoSpeech());
}

void DeckPanel::applyTempoOnLoad()
{
    const int modo = Settings::tempoOnLoad();
    tempoOnLoadPending = false;

    if (modo == 0)              // manter o tempo que ja estava: e o que sempre foi feito
        return;

    glideStartMs = -1.0;        // mexer no tempo cancela a volta do sync

    if (modo == 1)              // zerar: a faixa entra no BPM original dela
    {
        setSliderQuietly (tempoSlider, 0.0);
        return;
    }

    // Igualar ao deck que esta tocando. Precisa do grid desta faixa: se a analise ainda nao
    // terminou, fica pendente e isto e refeito quando ela chegar.
    const auto mine = engine.getBeats();

    if (! mine.known() || mine.bpm <= 0.0)
    {
        // Zera ja, para nao tocar com a sobra da faixa anterior enquanto a analise nao volta, e
        // refaz a conta quando o grid chegar.
        setSliderQuietly (tempoSlider, 0.0);
        tempoOnLoadPending = true;
        return;
    }

    if (outroDeck == nullptr || ! outroDeck->isPlaying() || ! outroDeck->getBeats().known())
    {
        setSliderQuietly (tempoSlider, 0.0);    // nao ha pista para seguir: entra no tempo dela
        return;
    }

    const double alvo = outroDeck->currentBpm();

    // A janela e em BPM, como o DJ pensa, mas com teto em porcentagem para a faixa lenta nao sofrer
    // mais que a rapida. Com a trava de tom ligada o tom nao mexe, entao da para abrir um pouco:
    // sem ela, 5 BPM a 126 mexeriam o tom em dois tercos de semitom, e isso se ouve.
    const double janela = engine.keyLock() ? 5.0 : 3.0;
    const double pct = (alvo / mine.bpm - 1.0) * 100.0;

    if (std::abs (alvo - mine.bpm) > janela || std::abs (pct) > 4.0)
    {
        setSliderQuietly (tempoSlider, 0.0);    // salto de estilo: entra no tempo dela, sem esticar
        return;
    }

    setSliderQuietly (tempoSlider, juce::jlimit (-8.0, 8.0, pct));
}

void DeckPanel::nudgeTempoBpm (double deltaBpm)
{
    const auto batidas = engine.getBeats();

    if (! batidas.known() || batidas.bpm <= 0.0)
    {
        nudgeTempo (deltaBpm > 0.0 ? 0.1 : -0.1);      // faixa sem grid: passo antigo, em porcentagem
        return;
    }

    const double agora = batidas.bpm * (1.0 + tempoSlider.getValue() / 100.0);
    const double alvo = std::round ((agora + deltaBpm) * 10.0) / 10.0;   // encosta no decimo
    const double querida = (alvo / batidas.bpm - 1.0) * 100.0;

    nudgeTempo (juce::jlimit (-8.0, 8.0, querida) - tempoSlider.getValue());
}

void DeckPanel::unload()
{
    // Nunca tira o disco que esta tocando.
    if (engine.isPlaying())
    {
        announce (tr (Txt::StillPlaying, letter));
        return;
    }

    if (engine.isLoaded())
    {
        engine.unload();
        waveform.clear();
        trackLabel.setText (tr (Txt::NoTrackLoaded), juce::dontSendNotification);
        timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
        warnedThirtySeconds = false;
        updatePlayButton();
    }

    announce (tr (Txt::Unloaded, letter));
}

void DeckPanel::toggleEffect (DeckEffects::Effect fx)
{
    if (fx == DeckEffects::loopOut)
    {
        const bool on = ! engine.getEffects().isOn (fx);
        setEffect (fx, on);

        if (engine.getEffects().isOn (fx) == on)
            announce (tr (on ? Txt::EffectOn : Txt::EffectOff, DeckEffects::nameOf (fx), letter));

        return;
    }

    const bool on = engine.getEffects().toggle (fx);
    updateEffectButtons();
    announce (tr (on ? Txt::EffectOn : Txt::EffectOff, DeckEffects::nameOf (fx), letter));
}

void DeckPanel::nudgeEq (DeckEffects::Band band, int direction)
{
    const auto value = engine.getEffects().nudgeEq (band, direction);
    updateEqLabel();
    announce (tr (Txt::EqValue, DeckEffects::nameOf (band), letter, value));
}

void DeckPanel::resetEq()
{
    engine.getEffects().resetEq();
    updateEqLabel();
    announce (tr (Txt::EqReset, letter));
}

void DeckPanel::effectsOff()
{
    engine.getEffects().allEffectsOff();
    updateEffectButtons();
    announce (tr (Txt::AllEffectsOff, letter));
}

void DeckPanel::updateEqLabel()
{
    auto& fx = engine.getEffects();
    eqLabel.setText (tr (Txt::EqLabel, fx.eqText (DeckEffects::high), fx.eqText (DeckEffects::mid), fx.eqText (DeckEffects::low)),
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

void DeckPanel::brake()
{
    if (! engine.isPlaying() || engine.isBraking())
        return;

    // Sem aviso falado, como o backspin: o som da freada ja diz tudo. O deck para quando ela acaba.
    userStopped = true;
    engine.brake();

    if (onUserStop)
        onUserStop();
}

void DeckPanel::filterFade()
{
    auto& fx = engine.getEffects();

    if (fx.isFilterFading())
    {
        fx.cancelFilterFade();
        announce (tr (Txt::FilterFadeCancelled, letter));
        return;
    }

    if (! engine.isPlaying())
    {
        announce (tr (Txt::DeckIdle, letter));
        return;
    }

    fx.startFilterFade();
    announce (tr (Txt::FilterFadeOn, letter));
}

void DeckPanel::updateEffectButtons()
{
    for (int i = 0; i < DeckEffects::numEffects; ++i)
        effectButtons[i].setToggleState (engine.getEffects().isOn ((DeckEffects::Effect) i), juce::dontSendNotification);
}

juce::String DeckPanel::setTempoFromController (double percent)
{
    const double current = tempoSlider.getValue();

    // O tempo mudou por outro caminho (Sync, trava do Sync, teclado) desde o ultimo valor do fader:
    // o fader fica "solto" ate passar pela posicao do tempo atual.
    if (! std::isnan (faderApplied) && std::abs (current - faderApplied) > 0.02)
        faderDetached = true;

    // Primeira vez que o fader mexe, com o tempo ja mudado (Sync antes de tocar no fader): solto tambem.
    if (std::isnan (faderApplied) && std::isnan (faderLast) && std::abs (current) > 0.005)
        faderDetached = true;

    faderApplied = std::numeric_limits<double>::quiet_NaN();

    if (faderDetached)
    {
        const bool crossed = ! std::isnan (faderLast) && (faderLast - current) * (percent - current) <= 0.0;
        faderLast = percent;

        if (! crossed && std::abs (percent - current) > 0.15)
        {
            faderApplied = current;

            if (faderHintSpoken)
                return {};

            faderHintSpoken = true;
            const auto b = engine.getBeats();
            const auto where = b.known() ? Beats::bpmText (b.bpm * (1.0 + current / 100.0))
                                         : tempoSlider.getTextFromValue (current);
            return tr (Txt::TempoFaderPickup, letter, where);
        }

        faderDetached = faderHintSpoken = false;
    }

    faderLast = percent;
    glideStartMs = -1.0;
    setSliderQuietly (tempoSlider, percent);
    faderApplied = tempoSlider.getValue();
    return tempoSpeech();
}

void DeckPanel::setTempoDirect (double percent)
{
    glideStartMs = -1.0;
    setSliderQuietly (tempoSlider, percent);
}

void DeckPanel::startSyncLock (const DeckEngine& other, double scale)
{
    lockWith = &other;
    lockScale = scale;
    lockMyPct = tempoSlider.getValue();
    lockTheirRatio = other.getTempoRatio();
    lockMyFile = engine.getFile();
    lockTheirFile = other.getFile();
    lockMyHand = engine.handMoves();
    lockTheirHand = other.handMoves();
    lastLockCheckMs = juce::Time::getMillisecondCounterHiRes();
    lockJumpPos = engine.isPlaying() ? engine.getPosition() : -1.0;
    lockTheirPos = -1.0;
    lockOffset = 0.0;           // o Sync acabou de encaixar: a fase a guardar e a do encaixe
    lockJogAtMs = 0.0;
    lockTakeOffset = false;
    lockClockMs = -1.0;
    lockDoubt = 0.0;
}

DeckPanel::BothPositions DeckPanel::readBothPositions (const DeckEngine& other) const
{
    BothPositions p;
    juce::uint32 meuBloco = 0, outroBloco = 0;
    double meuRelogio = 0.0, outroRelogio = 0.0;

    // As duas anotacoes sao do mesmo bloco, e de um bloco novo (a placa esta mesmo tocando)?
    for (int tentativa = 0; tentativa < 3; ++tentativa)
    {
        if (! engine.notedPlayhead (meuBloco, p.mine, meuRelogio) || ! other.notedPlayhead (outroBloco, p.theirs, outroRelogio))
            break;

        if (meuBloco == outroBloco && meuBloco != lockBlock)
        {
            p.clockMs = meuRelogio;
            p.block = meuBloco;
            return p;
        }
    }

    p.mine = engine.getPosition();
    p.theirs = other.getPosition();
    p.clockMs = -1.0;
    return p;
}

void DeckPanel::updateSyncLock()
{
    if (lockWith == nullptr)
        return;

    const auto& other = *lockWith;

    // Solta: o DJ mexeu no tempo deste deck; uma das faixas mudou.
    if (std::abs (tempoSlider.getValue() - lockMyPct) > 0.02
        || engine.getFile() != lockMyFile || other.getFile() != lockTheirFile
        || ! engine.getBeats().known() || ! other.getBeats().known())
    {
        lockWith = nullptr;
        return;
    }

    // O outro deck mudou de tempo: este acompanha (como o Sync dos programas de DJ).
    if (std::abs (other.getTempoRatio() - lockTheirRatio) > 1.0e-6)
    {
        const double pct = (other.getBeats().bpm * other.getTempoRatio() * lockScale / engine.getBeats().bpm - 1.0) * 100.0;

        if (std::abs (pct) > 8.0)
        {
            lockWith = nullptr;     // fora da faixa do fader: nao da para acompanhar
            return;
        }

        setSliderQuietly (tempoSlider, pct);
        lockMyPct = tempoSlider.getValue();
        lockTheirRatio = other.getTempoRatio();
    }

    const double now = juce::Time::getMillisecondCounterHiRes();

    // O DJ mexeu no jog. Isso NAO solta a trava: no mundo real o Sync nao salva o DJ que erra a
    // hora do disparo, e o jog e justamente como ele acerta isso. Quando a mao sai do jog, a trava
    // passa a guardar a fase que ele escolheu, em vez de desfazer o ajuste dele.
    // Vale o jog dos DOIS decks (decisao do DJ, 24/11, teste27): ele mexe no prato da musica que quer
    // encaixar, seja qual for o deck que manda. Ate a teste26 so o jog deste deck contava; o jog do
    // deck que manda era tratado como desvio, e este deck ia atras e desfazia o ajuste dele.
    const bool jogAqui = engine.handMoves() != lockMyHand;
    const bool jogLa = other.handMoves() != lockTheirHand;

    if (jogAqui || jogLa)
    {
        lockMyHand = engine.handMoves();
        lockTheirHand = other.handMoves();
        lockJogLa = jogLa && ! jogAqui;
        lockJogAtMs = now;
        lockJumpPos = -1.0;         // o jog andou com a agulha: isso nao e um pulo de Cue
        lockTheirPos = -1.0;
        lockTakeOffset = true;
        lockClockMs = -1.0;
        lockDoubt = 0.0;            // a fase vai mudar pela mao do DJ: a suspeita de antes nao vale
        engine.stopCatchUp();       // o alcance que estava em curso mirava a fase antiga
    }

    // Mao ainda no jog (e o empurrao do jog terminando de voltar): nada de mexer no meio do ajuste.
    if (lockTakeOffset && now - lockJogAtMs < 300.0)
    {
        lastLockCheckMs = now;
        lockJumpPos = engine.getPosition();
        lockClockMs = -1.0;
        return;
    }

    // A mao saiu do jog: a fase de agora e a que o DJ escolheu, e e ela que a trava passa a guardar.
    // Isso e feito na hora, sem esperar a conferida de meio segundo, para o ajuste dele nao escorrer.
    if (lockTakeOffset && engine.isPlaying() && other.isPlaying() && ! engine.isScrubbing())
    {
        lockTakeOffset = false;
        const auto juntas = readBothPositions (other);
        const double escolhida = beatPhaseOffsetAt (juntas.mine, other, juntas.theirs, lockScale);
        lockOffset = juce::jlimit (-0.5, 0.5, escolhida / engine.getBeats().period()) * engine.getBeats().period();
        SlowLog::noteSync (letter == "A" ? 0 : 1, juce::String ("guardou o encaixe escolhido no jog ")
                           + (lockJogLa ? "do outro deck" : "deste deck") + ": "
                           + SlowLog::decimal (lockOffset * 1000.0, 1) + " ms");
        lastLockCheckMs = now;
        lockJumpPos = juntas.mine;
        lockTheirPos = juntas.theirs;
        lockClockMs = juntas.clockMs;
        if (juntas.clockMs >= 0.0)
            lockBlock = juntas.block;
        return;
    }

    // As batidas, a cada meio segundo, com os dois tocando.
    // (O Play esperando a batida ainda nao saiu: nada a conferir.)
    if (now - lastLockCheckMs < 500.0 || ! engine.isPlaying() || ! other.isPlaying() || engine.isScrubbing()
        || engine.isStartPending() || other.isStartPending())
        return;

    // A agulha pulou desde a ultima conferida (Cue, hot cue, loop, procurar)? Entao as batidas sairam
    // do lugar pelo pulo, e nao por erro do grid: encaixa de novo, mesmo no ar (e o que o Sync promete).
    // Isso e conferido mesmo com uma correcao em curso: o Cue nao pode esperar ela terminar.
    //
    // As duas posicoes vem anotadas pela placa no fim do mesmo bloco de audio (teste25). Lidas pela
    // janela, uma logo depois da outra, as vezes um deck ja tinha andado um bloco e o outro nao: a
    // trava via um desvio de 11 ms que nao existia, corrigia, e na conferida seguinte desfazia. Pior:
    // se a janela parava um instante entre as duas leituras, o "desvio" era de 50 a 70 ms (os pares
    // +60/-60 dos diagnosticos de 23/11). E quanto a musica andou entre duas conferidas vem do relogio
    // do audio (as amostras tocadas), e nao do relogio da janela, que atrasa quando a tela para.
    const auto juntas = readBothPositions (other);
    const double pos = juntas.mine;
    const double elapsedSeconds = (juntas.clockMs >= 0.0 && lockClockMs >= 0.0)
                                      ? (juntas.clockMs - lockClockMs) / 1000.0
                                      : (now - lastLockCheckMs) / 1000.0;
    const double myBefore = lockJumpPos;
    const double expected = lockJumpPos + elapsedSeconds * engine.getTempoRatio();
    const bool jumped = lockJumpPos >= 0.0 && std::abs (pos - expected) > 0.12;
    const double theirBefore = lockTheirPos;
    const double theirExpected = theirBefore + elapsedSeconds * other.getTempoRatio();
    const bool theyJumped = theirBefore >= 0.0 && std::abs (juntas.theirs - theirExpected) > 0.12;

    lastLockCheckMs = now;
    lockJumpPos = pos;
    lockTheirPos = juntas.theirs;
    lockClockMs = juntas.clockMs;

    if (juntas.clockMs >= 0.0)
        lockBlock = juntas.block;

    // A diferenca que interessa e para a fase que a trava guarda (zero depois do Sync, ou a que
    // o DJ escolheu no jog).
    const double fase = beatPhaseOffsetAt (juntas.mine, other, juntas.theirs, lockScale);
    const double erro = fase - lockOffset;
    const int deck = letter == "A" ? 0 : 1;

    // Ate 3 ms ninguem ouve. Ate 40 ms: corrige com no maximo 0,5% de velocidade (a afinacao nao muda
    // de forma perceptivel). Mais que isso: encaixa de novo (aos poucos, ou pulando pelo caminho mais
    // curto se estiver longe demais). Deck no ar ou so no fone, tanto faz: a pre-escuta e tratada como
    // se estivesse no ar (decisao do DJ, 23/11). Ate a teste23, com o deck so no fone, todo desvio acima
    // de 40 ms virava salto na hora - e, recuando sempre, quase uma batida.
    // A folga e pequena de proposito: com um grid um tiquinho diferente da musica o erro cresce
    // sempre para o mesmo lado, e e uma folga grande que deixa a fase escorregar.
    const bool longe = std::abs (erro) > 0.040;

    // O pulo do OUTRO deck (o Cue do deck que manda) tambem interrompe a correcao em curso. Ate a
    // teste27 so o pulo deste deck contava: com uma correcao andando, o Cue do outro esperava ela
    // terminar e ainda mais meio segundo para "confirmar" (diagnostico de 24/11, 15:58:33 a 15:58:38).
    if (longe && (jumped || theyJumped || ! engine.isCatchingUp()))
    {
        // Para o diagnostico: quem saiu do lugar, este deck ou o outro (um MP3 que engasga no disco,
        // por exemplo, faz o outro andar menos do que devia).
        juce::String quem = jumped ? "este deck pulou" : theyJumped ? "o outro deck pulou" : "desvio sem pulo";

        if (theirBefore >= 0.0 && std::abs (juntas.theirs - theirExpected) > 0.012)
            quem << ", o outro deck andou " << SlowLog::decimal ((juntas.theirs - theirExpected) * 1000.0, 1)
                 << " ms fora do esperado";

        if (! engine.isOnAir())
            quem << ", so no fone";

        // Para o diagnostico (teste26): as posicoes que a trava usou para decidir, em segundos de cada
        // faixa, e de onde vieram (anotadas pela placa no mesmo bloco, ou lidas pela janela).
        quem << "; posicoes: este deck " << SlowLog::decimal (pos, 3) << " s";

        if (myBefore >= 0.0)
            quem << " (esperado " << SlowLog::decimal (expected, 3) << ")";

        quem << ", o outro " << SlowLog::decimal (juntas.theirs, 3) << " s";

        if (theirBefore >= 0.0)
            quem << " (esperado " << SlowLog::decimal (theirExpected, 3) << ")";

        quem << (juntas.clockMs >= 0.0 ? ", anotadas pela placa" : ", lidas pela janela")
             << ", " << SlowLog::decimal (elapsedSeconds, 2) << " s depois da conferida anterior";

        // Desvio grande sem pulo de agulha em nenhum dos dois decks: so corrige se aparecer de novo na
        // proxima conferida, meio segundo depois (decisao do DJ, 23/11). Um desvio de verdade continua
        // la; uma leitura errada some. Um pulo (Cue, hot cue) e corrigido na hora, como sempre.
        if (! jumped && ! theyJumped && lockDoubt == 0.0)
        {
            lockDoubt = erro;
            SlowLog::noteSync (deck, "trava fora por " + SlowLog::decimal (erro * 1000.0, 1) + " ms ("
                               + quem + "): espera a proxima conferida para confirmar");
            return;
        }

        if (lockDoubt != 0.0 && ! jumped && ! theyJumped)
            quem << ", confirmado";

        lockDoubt = 0.0;
        SlowLog::noteSync (deck, "trava fora por " + SlowLog::decimal (erro * 1000.0, 1) + " ms (" + quem + ")");
        engine.stopCatchUp();       // a correcao em curso mirava a fase de antes do pulo
        alignBeatsWith (other, lockScale, lockOffset, false, fase);
        lockJumpPos = engine.getPosition();
        lockTheirPos = other.getPosition();
        lockClockMs = -1.0;
        return;
    }

    // O desvio grande da conferida anterior nao se repetiu: era leitura errada, e nada foi mexido.
    if (lockDoubt != 0.0 && ! longe)
    {
        SlowLog::noteSync (deck, "o desvio de " + SlowLog::decimal (lockDoubt * 1000.0, 1)
                           + " ms nao se repetiu (leitura errada, nada corrigido)");
        lockDoubt = 0.0;
    }

    // Uma correcao em curso ja esta cuidando do desvio: deixa ela terminar.
    if (engine.isCatchingUp() || std::abs (erro) < 0.003)
        return;

    if (std::abs (erro) <= 0.040)
    {
        engine.startGentleCatchUp (erro, 0.5, 1.0, 10.0);
        SlowLog::noteSync (deck, "correcao da trava aos poucos de " + SlowLog::decimal (erro * 1000.0, 1) + " ms");
    }
}

juce::String DeckPanel::tempoSpeech()
{
    // Com o BPM conhecido, fala o numero ("126 BPM"), que e o que o DJ quer saber; senao, a porcentagem.
    const auto b = engine.getBeats();

    if (b.known())
        return Beats::bpmText (b.bpm * (1.0 + tempoSlider.getValue() / 100.0));

    return tr (Txt::TempoValue, letter, tempoSlider.getTextFromValue (tempoSlider.getValue()));
}

juce::String DeckPanel::setEqFromController (DeckEffects::Band band, double value01)
{
    const auto value = engine.getEffects().setEqKnob (band, value01);
    updateEqLabel();
    return tr (Txt::EqValue, DeckEffects::nameOf (band), letter, value);
}

juce::String DeckPanel::setFilterFromController (double value)
{
    return tr (Txt::FilterValue, letter, engine.getEffects().setFilterKnob (value));
}

juce::String DeckPanel::toggleHeadphoneCue (bool hasHeadphoneOutput)
{
    const bool on = ! engine.isHeadphoneCue();
    engine.setHeadphoneCue (on);

    juce::String s = tr (on ? Txt::PhonesOn : Txt::PhonesOff, letter);

    if (on && ! hasHeadphoneOutput)
        s << tr (Txt::PhonesNoOutput);

    return s;
}

void DeckPanel::reanalyseBpm (bool waitForResult, bool speakStart)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const auto file = engine.getFile();

    if (speakStart)
        announce (tr (Txt::Analysing, letter));
    clearTaps();
    gridShiftMs = 0.0;

    // A analise de agora ignora a tag e o que estava guardado (inclusive o tap).
    auto apply = [] (DeckPanel& panel, const TrackBeats& result)
    {
        if (! result.known())
        {
            announce (tr (Txt::BpmFailed, panel.name));
            return;
        }

        panel.engine.setBeats (result);       // guarda no lugar do antigo
        SlowLog::noteGrid (panel.letter == "A" ? 0 : 1, "analisado de novo: BPM " + SlowLog::decimal (result.bpm, 2)
                           + " (" + panel.engine.getFile().getFileName() + ")");
        announce (tr (Txt::DeckBpm, panel.name, Beats::bpmText (result.bpm)));
    };

    if (waitForResult)
    {
        apply (*this, Beats::analyseNow (file, 0.0));
        return;
    }

    juce::Component::SafePointer<DeckPanel> safe (this);

    Beats::analyse (file, 0.0, [safe, file, apply] (TrackBeats result)
    {
        if (safe != nullptr && safe->engine.getFile() == file)
            apply (*safe, result);
    });
}

void DeckPanel::cloneFrom (const DeckEngine& other, double otherTempoPercent, const juce::String& otherLetter)
{
    if (engine.isPlaying())
    {
        announce (tr (Txt::PlayingCantCopy, name));
        return;
    }

    if (! other.isLoaded())
    {
        announce (tr (Txt::OtherEmptyNoCopy, otherLetter));
        return;
    }

    if (! loadFile (other.getFile()))
    {
        announce (tr (Txt::CopyFailed));
        return;
    }

    // Mesmo andamento e mesmo grid (e a mesma faixa: o BPM e o mesmo).
    setSliderQuietly (tempoSlider, otherTempoPercent);

    if (other.getBeats().known())
        engine.setBeats (other.getBeats());

    // Mesmo ponto: lido agora, logo antes do Play, para as duas ficarem juntas.
    engine.setPosition (other.getPosition());

    if (other.isPlaying())
    {
        userStopped = false;
        engine.play();
    }

    updatePlayButton();
    refresh();
    announce (tr (Txt::CopiedFrom, name, otherLetter));

    if (onDjLoaded)
        onDjLoaded();
}

void DeckPanel::jumpToStart()
{
    if (! engine.isLoaded())
        return;

    // "Inicio" e onde a musica comeca, nao o byte zero do arquivo - quando a opcao do Config esta
    // marcada. Ela so era lida na hora de carregar; usando este comando para repor uma faixa no
    // ponto, o DJ caia no silencio que vem antes do primeiro kick.
    engine.setPosition (audioStart > 0.0 ? audioStart : 0.0);
    refresh();
    announce (tr (Txt::StartOfTrack, letter));
}

void DeckPanel::cuePlay()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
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

void DeckPanel::syncOff()
{
    lockWith = nullptr;

    // "Desliga o sync": o tempo volta ao original devagar (sem tranco na musica que esta no ar).
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (std::abs (tempoSlider.getValue()) < 0.005)
    {
        announce (tr (Txt::SyncAlreadyOriginal, letter));
        return;
    }

    lockWith = nullptr;
    glideFrom = tempoSlider.getValue();
    glideStartMs = juce::Time::getMillisecondCounterHiRes();
    announce (tr (Txt::SyncOff, letter));
}

void DeckPanel::updateTempoGlide()
{
    if (glideStartMs < 0.0)
        return;

    const double t = (juce::Time::getMillisecondCounterHiRes() - glideStartMs) / (tempoGlideSeconds * 1000.0);
    const double value = t >= 1.0 ? 0.0 : glideFrom * (1.0 - t);

    if (t >= 1.0)
        glideStartMs = -1.0;

    setSliderQuietly (tempoSlider, value);
}

void DeckPanel::resetTempo()
{
    glideStartMs = -1.0;
    setSliderQuietly (tempoSlider, 0.0);
    announce (tr (Txt::TempoBackToOriginal, letter));
}

namespace
{
    /** "+2", "-1" */
    juce::String signedSemitones (int s)    { return (s > 0 ? "+" : "") + juce::String (s); }
}

/** O tom da faixa com a mudanca do Modo Tom (vazio se o tom nao e conhecido). */
static juce::String shiftedKey (const DeckEngine& e)
{
    const auto key = e.getKey();
    return key.isEmpty() ? juce::String() : Tags::keyForSpeech (key, e.keySemitones());
}

void DeckPanel::shiftKey (int semitones)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::EmptyLoadFirst, name));
        return;
    }

    const int before = engine.keySemitones();
    engine.setKeySemitones (before + semitones);
    const int now = engine.keySemitones();
    juce::String s = now == 0 ? tr (Txt::KeyOriginal, letter) : tr (Txt::KeyShifted, letter, signedSemitones (now));

    if (now == before)
        s << tr (Txt::KeyAtLimit);

    if (const auto k = shiftedKey (engine); k.isNotEmpty())
        s << ". " << k;

    announce (s);
}

void DeckPanel::resetKey()
{
    engine.setKeySemitones (0);
    juce::String s = tr (Txt::KeyOriginal, letter);

    if (const auto k = shiftedKey (engine); k.isNotEmpty())
        s << ". " << k;

    announce (s);
}

void DeckPanel::toggleKeyLock()
{
    engine.setKeyLock (! engine.keyLock());
    announce (tr (engine.keyLock() ? Txt::KeyLockOn : Txt::KeyLockOff, letter));
}

void DeckPanel::speakKey()
{
    juce::String s = tr (Txt::KeyNow, letter);
    const auto k = shiftedKey (engine);
    s << (k.isNotEmpty() ? k : tr (Txt::KeyUnknown));

    if (engine.keySemitones() != 0)
        s << ", " << signedSemitones (engine.keySemitones());

    s << ". " << tr (engine.keyLock() ? Txt::KeyLockOn : Txt::KeyLockOff, letter);
    announce (s);
}

void DeckPanel::announceStatus()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    // D e L, como o Ctrl+F1 do MallMuzik, mas curto: so a faixa e se esta tocando.
    // (O tempo restante tem tecla propria: S e K. O BPM e o tom: A e B.)
    announce (tr (engine.isPlaying() ? Txt::StatusPlaying : Txt::StatusStopped, engine.getTrackName()));
}

void DeckPanel::speakRemaining()
{
    // S e K, como o F1 e o F2 do MallMuzik: so o que falta tocar.
    if (! engine.isLoaded())
    {
        announce (tr (Txt::LetterEmpty, letter));
        return;
    }

    announce (tr (Txt::Remaining, timeForSpeech (engine.getRemaining())));
}

void DeckPanel::refresh (bool updateText)
{
    if (! engine.isLoaded())
        return;

    updateTempoGlide();
    updateSyncLock();

    // O eco no ritmo: a duracao da batida acompanha o BPM e o andamento.
    {
        const double bpm = engine.currentBpm();
        engine.getEffects().setBeatSeconds (bpm > 20.0 ? 60.0 / bpm : 0.0);
    }

    // A freada acabou: o deck para de verdade.
    if (engine.finishBrakeIfDone())
        updatePlayButton();

    // Fade com filtro: chegou ao silencio, o deck para; se o DJ pausou antes, cancela.
    if (engine.getEffects().filterFadeFinished())
    {
        userStopped = true;
        engine.stop();
        engine.getEffects().cancelFilterFade();
        updatePlayButton();

        if (onUserStop)
            onUserStop();
    }
    else if (engine.getEffects().isFilterFading() && ! engine.isPlaying())
    {
        engine.getEffects().cancelFilterFade();
    }

    if (engine.getEffects().loopOutFinished())
        finishLoopOut();
    else if (engine.getEffects().isOn (DeckEffects::loopOut) && ! engine.isPlaying())
    {
        // O DJ pausou no meio do Loop Out: cancela, para o proximo Play nao sair mudo.
        engine.getEffects().setOn (DeckEffects::loopOut, false);
        engine.getLoop().exit();
        updateEffectButtons();
    }

    // Desenha so o que mexeu (a tira da agulha), em vez da onda inteira 16 vezes por segundo.
    waveform.refreshPlayhead();

    // O grid com zoom anda junto com a musica, entao desenha de novo quando a posicao mudou - seja
    // porque a faixa esta andando, seja porque o DJ pulou de lugar com o Cue ou um hot cue.
    const auto& batidas = engine.getBeats();

    if (engine.getPosition() != gridAt || batidas.bpm != gridBpm || batidas.anchor != gridAnchor)
    {
        gridAt = engine.getPosition();
        gridBpm = batidas.bpm;
        gridAnchor = batidas.anchor;
        gridView.repaint();
    }

    if (! updateText)
        return;

    timeLabel.setText (tr (Txt::TimeWithRemaining, timeShort (engine.getPosition()), timeShort (engine.getLength()),
                          timeShort (engine.getRemaining())),
                       juce::dontSendNotification);

    // Aviso falado quando faltam 30 segundos: hora de preparar a proxima faixa.
    if (engine.isPlaying() && engine.getLength() > 60.0 && ! automixing
        && engine.getRemaining() <= 30.0 && ! warnedThirtySeconds)
    {
        warnedThirtySeconds = true;

        if (Settings::speakThirtySeconds())
            announce (tr (Txt::ThirtySeconds, name), false);
    }
}

void DeckPanel::playStateChanged()
{
    updatePlayButton();

    if (! engine.isPlaying() && engine.hasFinished() && ! userStopped && ! automixing && Settings::speakTrackEnd())
        announce (tr (Txt::TrackEnded, name), false);
}

void DeckPanel::updatePlayButton()
{
    playButton.setToggleState (engine.isPlaying(), juce::dontSendNotification);
    // O desenho ao lado do texto: tocando mostra as duas barrinhas do pause, parado mostra o triangulo.
    playButton.getProperties().set ("icone", engine.isPlaying() ? "pause" : "play");
    playButton.repaint();
}

juce::String DeckPanel::tempoText()    { return tempoSlider.getTextFromValue (tempoSlider.getValue()); }

void DeckPanel::paint (juce::Graphics& g)
{
    // O painel e uma superficie calma; quem diz qual deck e a faixa de cor na lateral e a letra.
    auto r = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (palette.background);
    g.fillRoundedRectangle (r, 14.0f);

    juce::Path spine;
    spine.addRoundedRectangle (r.getX(), r.getY(), 6.0f, r.getHeight(), 3.0f, 3.0f, true, false, true, false);
    g.setColour (palette.accent);
    g.fillPath (spine);
}

void DeckPanel::resized()
{
    auto area = getLocalBounds().reduced (18);

    // Cabecalho: a letra do deck a esquerda; o nome da faixa e o tempo a direita dela.
    auto cabeca = area.removeFromTop (76);
    titleLabel.setBounds (cabeca.removeFromLeft (56));
    cabeca.removeFromLeft (10);
    trackLabel.setBounds (cabeca.removeFromTop (40).withTrimmedTop (4));
    timeLabel.setBounds (cabeca.removeFromTop (28));
    area.removeFromTop (6);
    waveform.setBounds (area.removeFromTop (64));
    area.removeFromTop (4);
    gridView.setBounds (area.removeFromTop (52));     // grid com zoom em volta da agulha
    area.removeFromTop (10);

    loadButton.setBounds (area.removeFromTop (56));
    area.removeFromTop (12);

    auto row = area.removeFromTop (62);
    playButton.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (6));
    cueButton.setBounds (row.withTrimmedLeft (6));
    area.removeFromTop (8);

    area.removeFromTop (6);
    tempoLabel.setBounds (area.removeFromTop (24));
    tempoSlider.setBounds (area.removeFromTop (40));

    area.removeFromTop (8);
    effectsLabel.setBounds (area.removeFromTop (24));
    // Duas fileiras de botoes (sao 7 efeitos): 4 em cima, 3 embaixo.
    constexpr int perRow = (DeckEffects::numEffects + 1) / 2;
    auto fxRows = area.removeFromTop (64);
    auto fxTop = fxRows.removeFromTop (32);
    const int w = fxTop.getWidth() / perRow;

    for (int i = 0; i < DeckEffects::numEffects; ++i)
    {
        auto& rowArea = i < perRow ? fxTop : fxRows;
        effectButtons[i].setBounds (rowArea.removeFromLeft (w).reduced (3, 2));
    }

    area.removeFromTop (6);
    eqLabel.setBounds (area.removeFromTop (24));
}
}
