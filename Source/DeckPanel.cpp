#include "SlowLog.h"
#include "DeckPanel.h"
#include "Speech.h"
#include "Settings.h"
#include "Beats.h"
#include "Tags.h"
#include "KeyDetect.h"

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
                             deckLetter == "A" ? Brasil::azul : juce::Colour (0xffc8102e) }),
      gridView (deckEngine, waveform.getThumbnail(),
                { p.button, p.text, p.text.withAlpha (0.55f), Brasil::amarelo, deckLetter == "A" ? Brasil::azul : juce::Colour (0xffc8102e) })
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
    addAndMakeVisible (gridView);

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

    // Na janela principal, a barra de espaco e o tap (Enter aciona os botoes).
    for (auto* b : { &loadButton, &playButton, &cueButton })
        b->spaceActivates = false;

    loadButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    cueButton.onClick  = [this] { cue(); };

    // Tempo (pitch)
    tempoLabel.setText (T ("Tempo"), juce::dontSendNotification);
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
            return T ("0% (original)");
        const bool fine = std::abs (v * 10.0 - std::round (v * 10.0)) > 0.05;
        return (v > 0 ? juce::String ("+") : juce::String()) + percent (v, fine ? 2 : 1);
    };
    tempoSlider.setTitle (T ("Tempo ") + letter);
    tempoSlider.setHelpText (hint (T ("Tempo"), keys.tempoDown + T (" e ") + keys.tempoUp));
    tempoSlider.onValueChange = [this] { engine.setTempoPercent (tempoSlider.getValue()); };
    tempoSlider.updateText();
    addAndMakeVisible (tempoSlider);

    // Efeitos: Filtro LP, Eco, Reverb, Filtro HP, Flanger, Phaser e Loop Out (botoes de alternancia: o NVDA diz "pressionado" quando ligado).
    effectsLabel.setText (T ("Efeitos"), juce::dontSendNotification);
    effectsLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (effectsLabel);

    eqLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (eqLabel);
    updateEqLabel();

    // Os efeitos ficam no modo Efeitos (F11): Ctrl (Deck A) ou Alt (Deck B) e o numero do efeito.
    const juce::String mod = letter == "A" ? "Ctrl+" : "Alt+";
    const juce::String effectKeys[] = { T ("modo Efeitos, ") + mod + "1",      // Filtro LP
                                        T ("modo Efeitos, ") + mod + "3",      // Eco
                                        T ("modo Efeitos, ") + mod + "4",      // Reverb
                                        T ("modo Efeitos, ") + mod + "2",      // Filtro HP
                                        T ("modo Efeitos, ") + mod + "5",      // Flanger
                                        T ("modo Efeitos, ") + mod + "6",      // Phaser
                                        T ("modo Efeitos, ") + mod + "7" };    // Loop Out
    static_assert (DeckEffects::numEffects == 7, "faltou a tecla de um efeito");

    for (int i = 0; i < DeckEffects::numEffects; ++i)
    {
        auto fx = (DeckEffects::Effect) i;
        auto& b = effectButtons[i];
        b.setButtonText (DeckEffects::nameOf (fx) + " " + letter);
        b.setHelpText (hint (T ("Liga ou desliga o efeito"), effectKeys[i]));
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

    engine.onPlayStateChanged = [this] { playStateChanged(); };
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (T ("Carregar faixa no ") + name,
                                                   Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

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
        juce::String s = name + T (" carregado: ") + engine.getTrackName();

        if (Settings::speakDurationOnLoad())
            s << T (". Duração ") + timeForSpeech (engine.getLength());

        int cues = 0;

        for (int i = 0; i < HotCues::count; ++i)
            if (engine.hasHotCue (i))
                ++cues;

        if (cues == 1)     s << T (". 1 hot cue");
        else if (cues > 1) s << ". " << cues << T (" hot cues");

        if (Settings::speakBpmNotices())
        {
            if (engine.getBeats().known())
                s << ". " << Beats::bpmText (engine.getBeats().bpm);
            else if (engine.getTags().bpm > 0.0)
                s << ". " << Beats::bpmText (engine.getTags().bpm);
        }

        if (Settings::speakKeyOnLoad())
            s << keyText();

        announce (s);
    }
}

void DeckPanel::hotCue (int index, bool erase, bool keyboard)
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    const juce::String n = T ("Hot cue ") + juce::String (index + 1);

    if (erase)
    {
        // Controladora: "Pad B3 vazio". Teclado (ja no modo Hot Cue): "Apagado 3".
        engine.clearHotCue (index);
        announce (keyboard ? T ("Apagado ") + juce::String (index + 1)
                           : T ("Pad ") + letter + juce::String (index + 1) + T (" vazio"));
    }
    else if (! engine.hasHotCue (index))
    {
        // Na controladora, marcar e silencioso: o pad acende. Pelo teclado nao ha luz: "Marcado 3".
        engine.setHotCue (index, engine.getPosition());

        if (keyboard)
            announce (T ("Marcado ") + juce::String (index + 1));
    }
    else
    {
        // Pula para o ponto. Na controladora, parado continua parado.
        // Pelo teclado (como no MallMuzik), o hot cue ja toca a partir do ponto.
        engine.setPosition (engine.getHotCue (index));
        warnedThirtySeconds = engine.getRemaining() <= 30.0;

        if (keyboard && ! engine.isPlaying())
        {
            userStopped = false;
            engine.play();
            updatePlayButton();
        }
        else if (! engine.isPlaying())
            announce (n + ", " + timeShort (engine.getHotCue (index)));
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
            return juce::String (n) + (n == 1 ? T (" batida") : T (" batidas"));
        }

        return juce::String (beats, 2).replaceCharacter ('.', ',') + T (" de batida");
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
        announce (name + T (" vazio."));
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
        announce (T ("Loop In ") + letter);
}

void DeckPanel::loopOut()
{
    LoopLog log (*this, "LOOP OUT");
    if (! engine.isLoaded())
        return;

    if (pendingLoopIn < 0.0)
    {
        if (engine.getLoop().isActive())
            announce (T ("Loop ") + letter + T (" já está ligado. Reloop sai do loop"));
        else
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
                announce (T ("Loop ") + letter + ", " + beatsText (beats));
        }
        else
            announce (T ("Não consegui criar o loop"));

        pendingLoopIn = -1.0;
        refresh();
        return;
    }

    if (engine.getLoop().activate (pendingLoopIn, engine.getPosition(), true, false))
    {
        if (Settings::speakLoopInOut())
            announce (T ("Loop ") + letter + ", " + secondsText (length));
    }
    else
        announce (T ("Não consegui criar o loop"));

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
    LoopLog log (*this, "SHIFT + RELOOP");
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
    LoopLog log (*this, factor < 1.0 ? "LOOP PELA METADE" : "LOOP EM DOBRO");
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (! loop.hasLoop())
    {
        announce (T ("Nenhum loop, ") + letter);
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
        announce (T ("Loop ") + letter + ", " + sizeText());
    else
        announce (T ("Limite do loop, ") + letter + ", " + sizeText());

    refresh();
}

void DeckPanel::autoLoop (double seconds)
{
    LoopLog log (*this, "PAD DE LOOP " + juce::String (seconds, 2));
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    auto& loop = engine.getLoop();
    const bool quantized = Settings::loopQuantize() && engine.getBeats().known();
    const double length = quantized ? seconds * engine.getBeats().period() : seconds;   // com Quantize, o valor e em batidas

    // O mesmo pad de novo, com o loop ligado: sai do loop.
    if (loop.isActive() && std::abs (loop.length() - length) < 0.01)
    {
        loop.exit();
        announce (T ("Loop ") + letter + " Off");
        return;
    }

    const double now = engine.getPosition();
    const double start = quantized ? juce::jmax (0.0, nearestBeat (engine.getBeats(), now)) : now;
    const double end = start + length;

    // Ja repetindo outro loop: o novo comeca daqui mesmo e volta na hora certa.
    // Com Quantize, o loop comeca na batida mais perto; se o fim ja passou, volta para o inicio na hora.
    // Loop pelos pads: o som ja mostra o loop, nao precisa falar o tamanho.
    if (! loop.activate (start, end, false, loop.isRepeating()))
        announce (T ("Não consegui criar o loop"));
    else if (quantized)
        announce (T ("Loop ") + letter + ", " + beatsText (seconds));     // em segundos, o som ja basta (pedido do DJ)

    pendingLoopIn = -1.0;
    refresh();
}

void DeckPanel::beatLoop (double beats)
{
    LoopLog log (*this, "TECLADO, LOOP " + juce::String (beats, 2) + " BATIDAS");

    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    if (! engine.getBeats().known())
    {
        announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    auto& loop = engine.getLoop();
    const double length = beats * engine.getBeats().period();

    // A mesma tecla de novo, com o loop ligado: sai do loop.
    if (loop.isActive() && std::abs (loop.length() - length) < 0.01)
    {
        loop.exit();
        announce (T ("Loop ") + letter + " Off");
        return;
    }

    if (length > DeckLoop::maxSeconds)
    {
        announce (T ("Loop maior que 32 segundos, ") + letter);
        return;
    }

    const double now = engine.getPosition();
    const double start = Settings::loopQuantize() ? juce::jmax (0.0, nearestBeat (engine.getBeats(), now)) : now;

    if (loop.activate (start, start + length, false, loop.isRepeating()))
        announce (T ("Loop ") + letter + ", " + beatsText (beats));
    else
        announce (T ("Não consegui criar o loop"));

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
        announce (name + T (" vazio."));
        return;
    }

    auto& loop = engine.getLoop();

    if (! loop.hasLoop())
        announce (T ("Nenhum loop guardado, ") + letter);
    else if (loop.reloop())
        announce (T ("Reloop ") + letter);

    refresh();
}

void DeckPanel::exitLoop()
{
    LoopLog log (*this, "TECLADO, SAIR DO LOOP");

    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    pendingLoopIn = -1.0;

    if (engine.getLoop().isActive())
    {
        engine.getLoop().exit();
        announce (T ("Loop ") + letter + " Off");
    }
    else
        announce (T ("Nenhum loop ligado, ") + letter);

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
    return T (". Tom ") + (spoken.isNotEmpty() ? spoken : key);
}

void DeckPanel::speakBpm()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    const auto b = engine.getBeats();

    if (! b.known())
    {
        announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    juce::String s = name + ": " + Beats::bpmText (engine.currentBpm());

    if (std::abs (engine.getPlayRatio() - 1.0) > 0.0005)
        s << T (", original ") << Beats::bpmText (b.bpm);

    if (b.fromTap)
        s << T (", ajustado por você");
    else if (engine.getTags().bpm > 0.0 && std::abs (engine.getTags().bpm - b.bpm) < 0.05)
        s << T (", da tag do arquivo");

    s << keyText();
    announce (s);
}

void DeckPanel::tap()
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    const double now = juce::Time::getMillisecondCounterHiRes();

    // Mais de 2 segundos sem bater: comeca de novo.
    if (! tapTimes.isEmpty() && now - tapTimes.getLast() > 2000.0)
        clearTaps();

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
            announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    b.bpm *= factor;
    b.fromTap = true;
    engine.setBeats (b);
    announce (T ("BPM ") + letter + ", " + (factor > 1.0 ? T ("dobro: ") : T ("metade: ")) + Beats::bpmText (engine.currentBpm()));
}

void DeckPanel::shiftDownbeat (int beatsToMove)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    // As batidas ficam no mesmo lugar; muda so qual delas e o 1 do compasso.
    b.anchor += beatsToMove * b.period();
    b.fromTap = true;
    engine.setBeats (b);
    refresh();
    announce (T ("Compasso ") + letter + (beatsToMove < 0 ? T (", uma batida antes") : T (", uma batida depois")));
}

void DeckPanel::downbeatHere()
{
    auto b = engine.getBeats();

    if (! engine.isLoaded() || ! b.known())
    {
        announce (engine.isLoaded() ? name + T (": BPM ainda não detectado. Use o tap") : name + T (" vazio."));
        return;
    }

    // Tocando, o DJ aperta quando ouve a batida: desconta o atraso da placa (como no tap).
    double here = engine.getPosition();

    if (engine.isPlaying())
        here = juce::jmax (0.0, here - outputLatencySeconds * engine.getPlayRatio());

    b.anchor = here;
    b.fromTap = true;
    engine.setBeats (b);
    gridShiftMs = 0.0;
    refresh();
    announce (T ("Batida 1 aqui, ") + letter);
}

void DeckPanel::speakGridPosition()
{
    const auto b = engine.getBeats();

    if (! engine.isLoaded() || ! b.known())
    {
        announce (engine.isLoaded() ? name + T (": BPM ainda não detectado. Use o tap") : name + T (" vazio."));
        return;
    }

    const auto p = GridView::positionOf (b, engine.getPosition());

    if (p.bar < 1)
        announce (T ("Antes do primeiro compasso, ") + letter);
    else
        announce (T ("Compasso ") + juce::String (p.bar) + T (", batida ") + juce::String (p.beatInBar));
}

void DeckPanel::nudgeGrid (double milliseconds)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        if (Settings::speakBpmNotices())
            announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    // Move todas as batidas juntas (o metronomo acompanha na hora).
    b.anchor += milliseconds / 1000.0;
    b.fromTap = true;
    engine.setBeats (b);
    gridShiftMs += milliseconds;

    const int total = juce::roundToInt (gridShiftMs);
    juce::String s = T ("Grid ") + letter + ", ";

    if (total == 0)
        s << T ("de volta ao ponto inicial");
    else
        s << std::abs (total) << T (" milissegundos ") << (total < 0 ? T ("mais cedo") : T ("mais tarde"));

    announce (s);
}

void DeckPanel::toggleMetronome (bool hasHeadphoneOutput)
{
    if (! engine.getBeats().known())
    {
        if (Settings::speakBpmNotices())
            announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    const bool on = ! engine.isMetronomeOn();
    engine.setMetronome (on);

    juce::String s = T ("Metrônomo ") + letter + (on ? ", On" : ", Off");

    if (on && ! hasHeadphoneOutput)
        s << T (". Atenção: sem saída de fone, o metrônomo vai para as caixas.");

    announce (s);
}

void DeckPanel::syncTo (const DeckEngine& other, const juce::String& otherLetter)
{
    glideStartMs = -1.0;
    const auto mine = engine.getBeats();

    if (! engine.isLoaded() || ! mine.known())
    {
        if (Settings::speakBpmNotices())
            announce (name + T (": BPM ainda não detectado. Use o tap"));
        return;
    }

    if (! other.isLoaded() || ! other.getBeats().known())
    {
        announce (T ("Deck ") + otherLetter + T (" sem BPM. Nada a acompanhar"));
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
    tempoSlider.setValue (juce::jlimit (-8.0, 8.0, pct), juce::sendNotificationSync);

    // Batidas alinhadas: os bumbos das duas faixas caem juntos.
    const double scale = other.currentBpm() > 0.0 ? target / other.currentBpm() : 1.0;   // 2 = esta faixa no dobro do BPM da outra
    alignBeatsWith (other, scale);

    juce::String s = T ("Sync ") + letter + ": " + Beats::bpmText (before) + T (" para ") + Beats::bpmText (engine.currentBpm());

    if (std::abs (pct) > 8.0)
        s << T (". Atenção: passou da faixa de 8% do tempo, ficou no limite");

    announce (s);
}

double DeckPanel::beatPhaseOffset (const DeckEngine& other, double scale) const
{
    // Em que ponto da batida cada faixa esta (0 = em cima da batida, 0,5 = no meio).
    auto frac = [] (double x) { return x - std::floor (x); };
    const auto mine = engine.getBeats();
    const auto theirs = other.getBeats();
    const double theirBeats = (other.getPosition() - theirs.anchor) / theirs.period();
    const double theirPhase = frac (theirBeats * scale);
    const double myPhase = frac ((engine.getPosition() - mine.anchor) / mine.period());

    // Diferenca mais curta, entre -meia e +meia batida, em segundos desta faixa.
    double diff = theirPhase - myPhase;

    if (diff >= 0.5)  diff -= 1.0;
    if (diff < -0.5)  diff += 1.0;

    return diff * mine.period();
}

void DeckPanel::alignBeatsWith (const DeckEngine& other, double scale)
{
    if (! engine.getBeats().known() || ! other.getBeats().known() || ! other.isLoaded())
        return;

    const double offset = beatPhaseOffset (other, scale);

    // Parado: ja fica no ponto certo. Tocando: alcanca aos poucos (ou pula, se estiver longe demais).
    if (! engine.isPlaying() || ! engine.startCatchUp (offset))
    {
        double target = engine.getPosition() + offset;

        if (target < 0.0)
            target += engine.getBeats().period();

        engine.setPosition (target);
        refresh();
    }
}

void DeckPanel::jump (double seconds)
{
    if (! engine.isLoaded())
        return;

    // Quantize: o Beat Jump e em batidas (1, 2, 4, 8...), e nao em segundos.
    const bool inBeats = Settings::loopQuantize() && engine.getBeats().known();
    const double amount = seconds;
    const juce::String amountText = (amount >= 0.0 ? T ("Mais ") : T ("Menos "))
                                    + (inBeats ? beatsText (std::abs (amount)) : secondsText (std::abs (amount)));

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
    return T ("Trim ") + letter + ", " + engine.setTrimKnob (value01);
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
        announce (name + T (" parado"));
        return false;
    }

    const auto& beats = engine.getBeats();
    const double beat = beats.known() ? beats.period() : 0.5;
    const double now = engine.getPosition();
    const double start = beats.known() && Settings::loopQuantize() ? juce::jmax (0.0, nearestBeat (beats, now)) : now;
    auto& loop = engine.getLoop();

    if (! loop.activate (start, start + beat, false, loop.isRepeating()))
    {
        announce (T ("Não consegui criar o loop"));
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
        // A agulha vai para onde o som comeca (pula o silencio do inicio da faixa).
        if (Settings::startAtSound())
        {
            const double start = DeckEngine::findAudioStart (engine.getFormatManager(), file);

            if (start > 0.0)
            {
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
                        announce (safe->name + T (": não consegui detectar o BPM. Use o tap"), false);
                    return;
                }

                safe->engine.setBeats (result);

                // O BPM da tag ja foi falado ao carregar; o da analise e falado agora (se o aviso estiver ligado).
                if (tagBpm <= 0.0 && Settings::speakBpmNotices())
                    announce (safe->name + ": " + Beats::bpmText (result.bpm), false);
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
        announce (name + T (" vazio. Carregue uma faixa primeiro."));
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
        engine.play();     // o som ja diz que tocou
    }

    updatePlayButton();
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
        announce (name + T (" vazio."));
        return;
    }

    if (cuePreviewing)
        return;     // tecla segurada: o teclado repete, mas e o mesmo toque

    if (engine.isPlaying() && automixing && ! Settings::autoCafCueStops())
    {
        // Opcao da secao Auto-CAF: o Cue nao para a musica durante a mixagem automatica.
        announce (T ("Cue ") + letter + T (" bloqueado pelo Auto-CAF"));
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

        if (std::abs (engine.getPosition() - engine.getCuePoint()) > 0.01)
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
    tempoSlider.setValue (tempoSlider.getValue() + deltaPercent, juce::sendNotificationSync);
    announce (tempoSpeech());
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
    if (fx == DeckEffects::loopOut)
    {
        const bool on = ! engine.getEffects().isOn (fx);
        setEffect (fx, on);

        if (engine.getEffects().isOn (fx) == on)
            announce (DeckEffects::nameOf (fx) + ", " + letter + (on ? ", On" : ", Off"));

        return;
    }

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

void DeckPanel::resetEq()
{
    engine.getEffects().resetEq();
    updateEqLabel();
    announce (T ("EQ ") + letter + T (" zerado"));
}

void DeckPanel::effectsOff()
{
    engine.getEffects().allEffectsOff();
    updateEffectButtons();
    announce (T ("Efeitos ") + letter + " Off");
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
    glideStartMs = -1.0;
    tempoSlider.setValue (percent, juce::sendNotificationSync);
    return tempoSpeech();
}

juce::String DeckPanel::tempoSpeech()
{
    // Com o BPM conhecido, fala o numero ("126 BPM"), que e o que o DJ quer saber; senao, a porcentagem.
    const auto b = engine.getBeats();

    if (b.known())
        return Beats::bpmText (b.bpm * (1.0 + tempoSlider.getValue() / 100.0));

    return T ("Tempo ") + letter + " " + tempoSlider.getTextFromValue (tempoSlider.getValue());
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

void DeckPanel::reanalyseBpm (bool waitForResult, bool speakStart)
{
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    const auto file = engine.getFile();

    if (speakStart)
        announce (T ("Analisando o BPM, ") + letter);
    clearTaps();
    gridShiftMs = 0.0;

    // A analise de agora ignora a tag e o que estava guardado (inclusive o tap).
    auto apply = [] (DeckPanel& panel, const TrackBeats& result)
    {
        if (! result.known())
        {
            announce (panel.name + T (": não consegui detectar o BPM. Use o tap"));
            return;
        }

        panel.engine.setBeats (result);       // guarda no lugar do antigo
        announce (panel.name + ": " + Beats::bpmText (result.bpm));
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
        announce (name + T (" está tocando. Pause antes de copiar a faixa."));
        return;
    }

    if (! other.isLoaded())
    {
        announce (T ("Deck ") + otherLetter + T (" vazio. Nada para copiar"));
        return;
    }

    if (! loadFile (other.getFile()))
    {
        announce (T ("Não consegui copiar a faixa"));
        return;
    }

    // Mesmo andamento e mesmo grid (e a mesma faixa: o BPM e o mesmo).
    tempoSlider.setValue (otherTempoPercent, juce::sendNotificationSync);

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
    announce (name + T (": cópia do Deck ") + otherLetter);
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

void DeckPanel::syncOff()
{
    // "Desliga o sync": o tempo volta ao original devagar (sem tranco na musica que esta no ar).
    if (! engine.isLoaded())
    {
        announce (name + T (" vazio."));
        return;
    }

    if (std::abs (tempoSlider.getValue()) < 0.005)
    {
        announce (T ("Sync ") + letter + T (" já está no tempo original"));
        return;
    }

    glideFrom = tempoSlider.getValue();
    glideStartMs = juce::Time::getMillisecondCounterHiRes();
    announce (T ("Sync ") + letter + " Off");
}

void DeckPanel::updateTempoGlide()
{
    if (glideStartMs < 0.0)
        return;

    const double t = (juce::Time::getMillisecondCounterHiRes() - glideStartMs) / (tempoGlideSeconds * 1000.0);
    const double value = t >= 1.0 ? 0.0 : glideFrom * (1.0 - t);

    if (t >= 1.0)
        glideStartMs = -1.0;

    tempoSlider.setValue (value, juce::sendNotificationSync);
}

void DeckPanel::resetTempo()
{
    glideStartMs = -1.0;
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

    if (engine.getBeats().known())
        s << " " << Beats::bpmText (engine.currentBpm()) << ".";

    s << keyText();

    // Trim fora do 0 dB: avisa (no mudo, o deck nao sai nas caixas).
    const float trim = engine.getTrimGain();

    if (trim <= 0.0f)
        s << T (" Trim no mudo!");
    else if (std::abs (juce::Decibels::gainToDecibels (trim)) >= 0.5f)
        s << T (" Trim ") << (trim > 1.0f ? "+" : "") << juce::roundToInt (juce::Decibels::gainToDecibels (trim)) << " dB.";

    // Ganho automatico (so fala se mudou alguma coisa).
    if (Loudness::enabled() && std::abs (engine.getAutoGainDb()) >= 0.5f)
        s << T (" Ganho automático ") << (engine.getAutoGainDb() > 0.0f ? "+" : "")
          << juce::roundToInt (engine.getAutoGainDb()) << " dB.";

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

    updateTempoGlide();

    if (engine.getEffects().loopOutFinished())
        finishLoopOut();
    else if (engine.getEffects().isOn (DeckEffects::loopOut) && ! engine.isPlaying())
    {
        // O DJ pausou no meio do Loop Out: cancela, para o proximo Play nao sair mudo.
        engine.getEffects().setOn (DeckEffects::loopOut, false);
        engine.getLoop().exit();
        updateEffectButtons();
    }

    waveform.repaint();
    gridView.repaint();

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

        if (Settings::speakThirtySeconds())
            announce (name + T (": faltam 30 segundos"), false);
    }
}

void DeckPanel::playStateChanged()
{
    updatePlayButton();

    if (! engine.isPlaying() && engine.hasFinished() && ! userStopped && ! automixing && Settings::speakTrackEnd())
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
    auto area = getLocalBounds().reduced (18);

    titleLabel.setBounds (area.removeFromTop (40));
    trackLabel.setBounds (area.removeFromTop (30));
    timeLabel.setBounds (area.removeFromTop (30));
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
