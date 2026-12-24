#include "SlowLog.h"
#include "Watchdog.h"
#include "DeckPanel.h"
#include "EscritaFundo.h"
#include "Speech.h"
#include "Settings.h"
#include "Beats.h"
#include "Tags.h"
#include "KeyDetect.h"
#include "Lang.h"
#include "Queda.h"
#include "CaixaArquivo.h"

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
    // Nome comprido: corta com reticencias (o nome inteiro sai na caixinha do mouse), sem espremer as letras.
    trackLabel.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (trackLabel);

    timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    timeLabel.setFont (juce::FontOptions (18.0f));
    timeLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (timeLabel);

    // Etiqueta dos stems (beta7): quem enxerga ve o estado sem perguntar. Fora do NVDA e do Tab.
    etiquetaStems.setAccessible (false);
    etiquetaStems.setWantsKeyboardFocus (false);
    etiquetaStems.setInterceptsMouseClicks (false, false);
    etiquetaStems.setJustificationType (juce::Justification::centred);
    etiquetaStems.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    // Texto colorido, sem caixa (0.75): com caixa parecia um botao.
    etiquetaStems.setJustificationType (juce::Justification::centredRight);
    etiquetaStems.setColour (juce::Label::textColourId, Tema::amarelo);
    addChildComponent (etiquetaStems);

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

    // --- Tela para o mouse (fase 1, beta2) ---
    // O tempo fica em pe, na lateral de fora do deck, como na controladora: para cima acelera.
    // O valor sai num rotulo separado (verde no tempo original); o NVDA continua lendo o do slider.
    tempoSlider.setSliderStyle (juce::Slider::LinearVertical);
    tempoSlider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    tempoSlider.getProperties().set ("zeroVerde", true);
    tempoLabel.setVisible (false);      // o "Tempo" escrito: na tela nova o controle se explica sozinho

    tempoValueLabel.setAccessible (false);
    tempoValueLabel.setJustificationType (juce::Justification::centred);
    tempoValueLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (tempoValueLabel);

    bpmLabel.setAccessible (false);     // a tecla L ja fala o BPM
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    addAndMakeVisible (bpmLabel);

    syncButton.setButtonText (tr (Txt::MouseSync));
    syncButton.setToggleable (true);
    syncButton.onClick = [this]
    {
        // Ligado: solta a trava e o tempo fica onde esta (como no Mixxx). Desligado: o mesmo da tecla S.
        if (isSyncLocked())
            releaseSyncLock();
        else if (onSyncClicked)
            onSyncClicked();

        atualizaTelaMouse();
    };

    keyLockButton.setButtonText (tr (Txt::MouseKeyLock));
    keyLockButton.setToggleable (true);
    keyLockButton.onClick = [this] { toggleKeyLock(); atualizaTelaMouse(); };

    tempoZeroButton.setButtonText (tr (Txt::MouseTempoOriginal));
    tempoZeroButton.onClick = [this] { resetTempo(); };

    bendUpButton.setButtonText (tr (Txt::MouseBendUp));
    bendDownButton.setButtonText (tr (Txt::MouseBendDown));

    for (auto* b : { &syncButton, &keyLockButton, &tempoZeroButton })
        TelaMouse::soMouse (*b);

    for (auto* b : { &syncButton, &keyLockButton, &tempoZeroButton,
                     static_cast<CafButton*> (&bendUpButton), static_cast<CafButton*> (&bendDownButton) })
        addAndMakeVisible (*b);

    // O botao do deck mostra "Carregar" para quem enxerga; o NVDA continua dizendo "Deck A".
    loadButton.setTitle (name);
    loadButton.setButtonText (tr (Txt::Carregar));
    atualizaTelaMouse();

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
        // Na tela so o nome do efeito (cabe no botao); o NVDA continua ouvindo "Filtro LP A" pelo titulo.
        b.setTitle (DeckEffects::nameOf (fx) + " " + letter);
        b.setButtonText (DeckEffects::nameOf (fx));
        b.setHelpText (hint (tr (Txt::EffectToggleHint), effectKeys[i]));
        b.setToggleable (true);
        b.onClick = [this, fx] { toggleEffect (fx); };
        // So mouse: fora do Tab (quem usa teclado tem o modo Efeitos, F11).
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    // Fase 2 da tela (0.75): hot cues 1 a 8 (clique marca ou toca; Shift+clique apaga) e os loops
    // e o avanco de 5 s. Os mesmos caminhos das teclas e dos pads; fora do Tab (o teclado tem os
    // modos do F11); o NVDA ouve o nome completo pelo titulo.
    for (int i = 0; i < hotCuesNaTela; ++i)
    {
        auto& b = hotCueButtons[i];
        b.setButtonText (juce::String (i + 1));
        b.setTitle (tr (Txt::MouseHotCueTitle, i + 1, letter));
        b.setHelpText (tr (Txt::MouseHotCueHint));
        b.setToggleable (true);
        // Laranja = ponto marcado (a mesma cor do numero na barrinha da faixa); verde fica para
        // "ligado ou tocando" (0.75, Be My Eyes). A cor e posta depois da paleta, mais abaixo.
        b.onClick = [this, i] { hotCue (i, juce::ModifierKeys::currentModifiers.isShiftDown(), false); atualizaTelaMouse(); };
        TelaMouse::soMouse (b);
        addAndMakeVisible (b);
    }

    const std::pair<Txt, Txt> nomesLoop[botoesLoop] = {
        { Txt::MouseLoop4, Txt::MouseLoop4Title },       { Txt::MouseLoopInOut, Txt::MouseLoopInOutTitle },
        { Txt::MouseReloop, Txt::MouseReloopTitle },     { Txt::MouseLoopHalf, Txt::MouseLoopHalfTitle },
        { Txt::MouseLoopDouble, Txt::MouseLoopDoubleTitle }, { Txt::MouseLoopExit, Txt::MouseLoopExitTitle },
        { Txt::MouseBack5, Txt::MouseBack5Title },       { Txt::MouseForward5, Txt::MouseForward5Title } };

    for (int i = 0; i < botoesLoop; ++i)
    {
        auto& b = loopButtons[i];
        b.setButtonText (tr (nomesLoop[i].first));
        b.setTitle (tr (nomesLoop[i].second, letter));
        b.getProperties().set ("letraMiuda", true);
        TelaMouse::soMouse (b);
        addAndMakeVisible (b);
    }

    loopButtons[loop4].setToggleable (true);
    loopButtons[loop4].onClick      = [this] { beatLoop (4.0); atualizaTelaMouse(); };
    loopButtons[loopInOutB].onClick = [this] { loopInOut(); atualizaTelaMouse(); };
    loopButtons[reloopB].onClick    = [this] { reloopOnly(); atualizaTelaMouse(); };
    loopButtons[loopMetade].onClick = [this] { loopResize (0.5); };
    loopButtons[loopDobro].onClick  = [this] { loopResize (2.0); };
    loopButtons[loopSair].onClick   = [this] { exitLoop(); atualizaTelaMouse(); };
    loopButtons[volta5].onClick     = [this] { seek (-5.0); };
    loopButtons[avanca5].onClick    = [this] { seek (5.0); };

    // Fase 4 da tela (0.75-beta5): os mesmos caminhos das teclas do modo BPM e dos knobs do Beat FX.
    const std::pair<Txt, Txt> nomesBpm[botoesBpm] = {
        { Txt::MouseTap, Txt::MouseTapTitle },       { Txt::MouseBpmMetade, Txt::MouseBpmMetadeTitle },
        { Txt::MouseBpmDobro, Txt::MouseBpmDobroTitle }, { Txt::MouseMetronomo, Txt::MouseMetronomoTitle } };

    for (int i = 0; i < botoesBpm; ++i)
    {
        auto& b = bpmButtons[i];
        b.setButtonText (tr (nomesBpm[i].first));
        b.setTitle (tr (nomesBpm[i].second, letter));
        b.getProperties().set ("letraMiuda", true);
        TelaMouse::soMouse (b);
        addAndMakeVisible (b);
    }

    bpmButtons[bTap].onClick       = [this] { tap(); };
    bpmButtons[bMetade].onClick    = [this] { scaleBpm (0.5); };
    bpmButtons[bDobro].onClick     = [this] { scaleBpm (2.0); };
    bpmButtons[bMetronomo].setToggleable (true);
    bpmButtons[bMetronomo].onClick = [this] { toggleMetronome (temSaidaDeFone == nullptr || temSaidaDeFone()); atualizaTelaMouse(); };

    for (auto* k : { &forcaKnob, &ecoKnob })
    {
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k->setColour (juce::Slider::rotarySliderFillColourId, palette.accent);
        k->setAccessible (false);       // o teclado e a controladora ja tem os seus caminhos
        TelaMouse::soMouse (*k);
        addAndMakeVisible (*k);
    }

    // Forca: vale para os efeitos ligados do deck; sem nenhum ligado, para o Eco (o mais usado).
    forcaKnob.setRange (0.0, 1.0, 0.01);
    forcaKnob.setValue (forcaDoEfeito(), juce::dontSendNotification);
    forcaKnob.onValueChange = [this]
    {
        auto& fx = engine.getEffects();
        bool algum = false;

        for (int i = 0; i < DeckEffects::numEffects; ++i)
            if (fx.isOn ((DeckEffects::Effect) i))
            {
                fx.setDepth ((DeckEffects::Effect) i, (float) forcaKnob.getValue());
                algum = true;
            }

        if (! algum)
            fx.setDepth (DeckEffects::echo, (float) forcaKnob.getValue());
    };

    // Tempo do Eco: 6 posicoes, as mesmas do BEAT da FLX4.
    ecoKnob.setRange (0.0, 5.0, 1.0);
    ecoKnob.setValue (engine.getEffects().echoStep(), juce::dontSendNotification);
    ecoKnob.onValueChange = [this] { engine.getEffects().setEchoStep (juce::roundToInt (ecoKnob.getValue())); };

    // Ordem do Tab dentro do deck.
    loadButton.setExplicitFocusOrder (1);
    playButton.setExplicitFocusOrder (2);
    cueButton.setExplicitFocusOrder (3);
    tempoSlider.setExplicitFocusOrder (4);

    applyPalette (*this, palette);

    // Hot cue aceso em laranja, depois da paleta (que pinta todos os botoes com a cor do deck).
    for (auto& b : hotCueButtons)
    {
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff7a00));
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    }
    tempoSlider.setColour (juce::Slider::backgroundColourId, Tema::fundoCtrl);
    atualizaTelaMouse();

    // Depois da paleta: o nome do deck fica na cor do deck (e a primeira coisa que quem enxerga
    // procura na tela) e o tempo decorrido fica mais discreto que o nome da faixa.
    titleLabel.setColour (juce::Label::textColourId, palette.accent);
    // O tempo e desenhado pelo paint (0.75-beta5: o "faltam" em negrito); o rotulo continua com o
    // texto para o NVDA, mas sem cor.
    timeLabel.setColour (juce::Label::textColourId, juce::Colours::transparentBlack);
    // A alca do tempo na cor do deck (0.75-beta5, Be My AI), como o "0,0%" embaixo dela.
    tempoSlider.setColour (juce::Slider::thumbColourId, palette.accent);
    // O texto do EQ mais claro (contraste, Be My AI).
    eqLabel.setColour (juce::Label::textColourId, Tema::gelo);

    engine.onPlayStateChanged = [this] { playStateChanged(); };
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::LoadTrackInto, name),
                                                   Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Carregar faixa");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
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

void DeckPanel::paraParaTrocar()
{
    userStopped = true;
    engine.stop();
    updatePlayButton();

    if (onUserStop)
        onUserStop();
}

bool DeckPanel::liberaTrocaTocando (const juce::File& file)
{
    // Carregar faixa num deck tocando (0.81-beta6, como no VirtualDJ; decisao do DJ, 18/12): recusar e
    // avisar (padrao, como antes), parar e carregar, perguntar (o LOAD de novo em 3 s confirma) ou
    // carregar so se o deck nao estiver no ar (volume vezes crossfader no limite do "no ar" do Sync).
    const double agora = juce::Time::getMillisecondCounterHiRes();
    const auto arquivo = " (" + file.getFileName() + ")";

    switch (Settings::loadWhilePlaying())
    {
        case 1:
            SlowLog::noteLoad ("Deck " + letter + ": LOAD parou o deck que tocava" + arquivo);
            paraParaTrocar();
            return true;

        case 2:
            if (perguntaTrocaEm >= 0.0 && agora - perguntaTrocaEm <= 3000.0)
            {
                perguntaTrocaEm = -1.0;
                SlowLog::noteLoad ("Deck " + letter + ": LOAD confirmado, parou o deck que tocava" + arquivo);
                paraParaTrocar();
                return true;
            }

            perguntaTrocaEm = agora;
            perguntaTroca = file;
            SlowLog::noteLoad ("Deck " + letter + ": LOAD perguntou, o deck estava tocando" + arquivo);
            announce (tr (Txt::PerguntaTrocaTocando, name));
            return false;

        case 3:
            if (engine.channelVolume() * engine.crossfaderGain() <= 0.05f)
            {
                SlowLog::noteLoad ("Deck " + letter + ": LOAD parou o deck que tocava fora do ar" + arquivo);
                paraParaTrocar();
                return true;
            }

            SlowLog::noteLoad ("Deck " + letter + ": LOAD recusado, o deck estava no ar" + arquivo);
            announce (tr (Txt::NoArNaoCarrega, name));
            return false;

        default:
            SlowLog::noteLoad ("Deck " + letter + ": LOAD recusado, o deck estava tocando" + arquivo);
            announce (tr (Txt::PlayingCantLoad, name));
            return false;
    }
}

bool DeckPanel::confirmaPerguntaDeTroca()
{
    // O duplo toque no LOAD chega como "copiar do outro deck"; com a pergunta no ar, ele confirma.
    if (! engine.isPlaying() || Settings::loadWhilePlaying() != 2 || perguntaTrocaEm < 0.0
        || juce::Time::getMillisecondCounterHiRes() - perguntaTrocaEm > 3000.0)
        return false;

    loadInBackground (perguntaTroca);
    return true;
}

void DeckPanel::loadInBackground (const juce::File& file, bool peloDj)
{
    // Medicao do LOAD (0.81-beta6, pedido do DJ, 18/12): do pedido ate a fala, em milissegundos, e o
    // motivo quando o LOAD e recusado. Antes o registro so tinha o segundo do botao e o da faixa no deck.
    const double agora = juce::Time::getMillisecondCounterHiRes();

    if (engine.isPlaying())
    {
        // O Show Me nunca troca a musica que esta tocando.
        if (! peloDj)
        {
            SlowLog::noteLoad ("Deck " + letter + ": LOAD recusado, o deck estava tocando (" + file.getFileName() + ")");
            announce (tr (Txt::PlayingCantLoad, name));
            return;
        }

        if (! liberaTrocaTocando (file))
            return;
    }

    if (pendingLoad != juce::File() && pendingLoad != file)
        SlowLog::noteLoad ("Deck " + letter + ": LOAD de " + pendingLoad.getFileName()
                           + " trocado por outra faixa antes de entrar");

    loadPedidoEm = agora;
    loadPreparadoEm = -1.0;

    if (DeckEngine::isWarm (file))
    {
        loadPreparadoEm = agora;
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
            safe->loadPreparadoEm = juce::Time::getMillisecondCounterHiRes();
            safe->loadFromLibrary (file);

            // O Play que chegou com a faixa a caminho toca a faixa nova (nunca a antiga).
            if (std::exchange (safe->playWhenLoaded, false) && safe->engine.isLoaded()
                && safe->engine.getFile() == file && ! safe->engine.isPlaying())
                safe->togglePlay();
        }
    });
}

void DeckPanel::loadFromLibrary (const juce::File& file)
{
    const double pedido = std::exchange (loadPedidoEm, -1.0);
    const double preparado = std::exchange (loadPreparadoEm, -1.0);

    if (engine.isPlaying())
    {
        SlowLog::noteLoad ("Deck " + letter + ": LOAD recusado, o deck estava tocando (" + file.getFileName() + ")");
        announce (tr (Txt::PlayingCantLoad, name));
        return;
    }

    const double abrir = juce::Time::getMillisecondCounterHiRes();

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

        if (Settings::keyFormat() != 0)
            s << keyText();

        // O ano da faixa, logo depois do tom (0.75-beta4; caixa desmarcada no comeco).
        if (Settings::speakYearOnLoad() && engine.getTags().year.isNotEmpty())
            s << ". " << tr (Txt::AnoFaixa, engine.getTags().year);

        announce (s);

        if (pedido >= 0.0)
        {
            const double fala = juce::Time::getMillisecondCounterHiRes();
            const auto ms = [] (double v) { return juce::String (juce::roundToInt (juce::jmax (0.0, v))); };
            const auto texto = "LOAD em " + ms (fala - pedido) + " ms ate a fala (preparar a faixa "
                               + ms ((preparado >= 0.0 ? preparado : abrir) - pedido) + " ms, abrir no deck "
                               + ms (fala - abrir) + " ms)";
            SlowLog::completaUltimaCarga (", " + texto);

            if (fala - pedido >= 700.0)
                SlowLog::write ("LOAD demorado no deck " + letter + " (" + texto + ")", fala - pedido);
        }

        // Uma tela parada logo depois diz que veio do LOAD (o desenho da onda nova).
        SlowLog::lastAction() = "carregou uma faixa no deck " + letter;

        if (onDjLoaded)
            onDjLoaded();
    }
    else
    {
        SlowLog::noteLoad ("Deck " + letter + ": LOAD recusado, o arquivo nao abriu (" + file.getFileName() + ")");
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
        // Controladora: so "Apagado" (decisao do DJ, 07/12: quem apertou o pad sabe qual foi; o antigo
        // "Pad B3 vazio" parecia dizer que nao havia nada para apagar). Teclado (modo Hot Cue): "Apagado 3".
        engine.clearHotCue (index);
        announce (keyboard ? tr (Txt::HotCueErased, index + 1) : tr (Txt::PadErased));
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
        // Com Sync, o hot cue chega no tempo do outro deck (modelo do Mixxx, teste29): tocando, o ponto de
        // chegada ja cai na batida; parado, o disparo e um Play no tempo. O ajuste do jog guardado pela
        // trava continua valendo, como no Play (decisao do DJ, 24/11, teste26).
        const juce::String oQue = "hot cue " + juce::String (index + 1);

        // Slip (0.81-beta5): pad segurado na controladora; ao soltar, volta onde a musica estaria.
        if (! keyboard)
            slipComeca (Slip::hotCue, index);

        if (engine.isPlaying())
            setPositionInTime (engine.getHotCue (index), oQue.toRawUTF8());
        else
            engine.setPosition (engine.getHotCue (index));

        warnedThirtySeconds = engine.getRemaining() <= 30.0;

        if (! engine.isPlaying())
        {
            userStopped = false;
            startInTime (("no " + oQue).toRawUTF8());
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
    : panel (p), action (a), before (p.loopState()), spokenBefore (announcementCount()),
      ativoAntes (p.engine.getLoop().isActive())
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

    // Fora da janela (0.80-beta3); o limite de 300 KB continua.
    EscritaFundo::acrescentar (Settings::dataFolder().getChildFile ("loops.txt"), line, 300 * 1024);

    panel.slipDepoisDoLoop (ativoAntes, action);
}

//==============================================================================
void DeckPanel::toggleSlip()
{
    slip.ligado = ! slip.ligado;

    if (! slip.ligado)
        slip.origem = Slip::nada;       // desligou no meio: a musica segue de onde esta

    announce (tr (slip.ligado ? Txt::SlipOn : Txt::SlipOff, letter));
}

double DeckPanel::slipPosicao() const
{
    const double passou = (juce::Time::getMillisecondCounterHiRes() - slip.desdeMs) / 1000.0;
    return slip.inicio + passou * engine.getTempoRatio();
}

void DeckPanel::slipComeca (Slip::Origem origem, int pad)
{
    // So com o Slip ligado e a musica tocando; uma referencia de cada vez (a primeira vale).
    if (! slip.ligado || slip.origem != Slip::nada || ! engine.isLoaded() || ! engine.isPlaying())
        return;

    slip.origem = origem;
    slip.pad = pad;
    slip.inicio = engine.getPosition();
    slip.desdeMs = juce::Time::getMillisecondCounterHiRes();
}

void DeckPanel::slipVolta()
{
    if (slip.origem == Slip::nada)
        return;

    const double destino = juce::jlimit (0.0, juce::jmax (0.0, engine.getLength() - 0.05), slipPosicao());
    slip.origem = Slip::nada;
    engine.setPosition (destino);
    refresh();
}

void DeckPanel::slipDepoisDoLoop (bool ativoAntes, const juce::String& acao)
{
    // O Loop Roll tem a conta dele (vale com ou sem o Slip).
    if (! slip.ligado || acao.startsWith ("LOOP ROLL") || roll.ativo)
        return;

    const bool ativoAgora = engine.getLoop().isActive();

    if (! ativoAntes && ativoAgora)
        slipComeca (Slip::loop);
    else if (ativoAntes && ! ativoAgora && slip.origem == Slip::loop)
        slipVolta();
}

void DeckPanel::scratchTouch (bool down)
{
    // No ajuste do loop pelo jog, a mao em cima do jog nao segura a musica (o giro move o loop).
    if (ajusteLoop.borda >= 0)
        return;

    if (down)
    {
        slipComeca (Slip::scratch);
        engine.scratchTouch (true);
        return;
    }

    if (slip.origem == Slip::scratch)
    {
        // Como a censura: termina o arraste e a musica segue de onde estaria (sem backspin).
        const double destino = juce::jlimit (0.0, juce::jmax (0.0, engine.getLength() - 0.05), slipPosicao());
        slip.origem = Slip::nada;
        engine.endCensor (destino);
        refresh();
        return;
    }

    engine.scratchTouch (false);
}

bool DeckPanel::loopAdjust (int borda)
{
    auto& loop = engine.getLoop();

    if (! engine.isLoaded() || ! loop.isActive())
    {
        ajusteLoop.borda = -1;
        return false;
    }

    loopAdjustApply();      // o que o jog ainda nao tinha aplicado

    if (ajusteLoop.borda == borda)
    {
        ajusteLoop.borda = -1;
        ajusteLoop.stopTimer();
        const double ponto = borda == 0 ? loop.loopStart() : loop.loopEnd();
        const int decimos = juce::roundToInt (ponto * 10.0);
        const juce::String quando = juce::String (decimos / 600) + ":" + juce::String ((decimos / 10) % 60).paddedLeft ('0', 2)
                                    + "," + juce::String (decimos % 10);
        announce (tr (borda == 0 ? Txt::LoopAjusteInicioEm : Txt::LoopAjusteFimEm, quando, letter));
        return true;
    }

    ajusteLoop.borda = borda;
    ajusteLoop.pendente = 0.0;
    announce (tr (borda == 0 ? Txt::LoopAjusteInicio : Txt::LoopAjusteFim, letter));
    return true;
}

void DeckPanel::loopAdjustMove (double seconds)
{
    if (ajusteLoop.borda < 0)
        return;

    ajusteLoop.pendente += seconds;

    if (! ajusteLoop.isTimerRunning())
        ajusteLoop.startTimer (80);
}

void DeckPanel::loopAdjustApply()
{
    auto& loop = engine.getLoop();

    if (ajusteLoop.borda < 0 || ! loop.isActive())
    {
        // O loop foi desligado por outro botao: sai do ajuste (o jog volta a ser jog).
        ajusteLoop.borda = -1;
        ajusteLoop.pendente = 0.0;
        ajusteLoop.stopTimer();
        return;
    }

    if (std::abs (ajusteLoop.pendente) < 1.0e-4)
    {
        ajusteLoop.stopTimer();
        return;
    }

    const double ini = loop.loopStart(), fim = loop.loopEnd();
    const double d = ajusteLoop.pendente;
    ajusteLoop.pendente = 0.0;
    LoopLog log (*this, juce::String (ajusteLoop.borda == 0 ? "AJUSTE DO INICIO " : "AJUSTE DO FIM ") + juce::String (d, 3));

    if (ajusteLoop.borda == 0)
        loop.ajusta (juce::jlimit (0.0, fim - DeckLoop::minSeconds, ini + d), fim);
    else
        loop.ajusta (ini, juce::jlimit (ini + DeckLoop::minSeconds, juce::jmin (engine.getLength(), ini + DeckLoop::maxSeconds), fim + d));

    refresh();
}

void DeckPanel::babyScratch (bool down, bool noHotCue)
{
    if (down)
    {
        if (baby.ativo || ! engine.isLoaded())
            return;

        baby.noHotCue = noHotCue;
        baby.tocava = engine.isPlaying();

        if (noHotCue)
        {
            // O primeiro hot cue marcado (pelo numero); sem nenhum, o ponto de cue comum (decisao do DJ).
            double alvo = engine.getCuePoint();

            for (int i = 0; i < HotCues::count; ++i)
                if (engine.hasHotCue (i)) { alvo = engine.getHotCue (i); break; }

            engine.setPosition (alvo);
        }

        baby.ancora = engine.getPosition();
        baby.desdeMs = juce::Time::getMillisecondCounterHiRes();   // antes de segurar o disco (pode demorar)

        if (baby.tocava ? ! engine.startCensor() : false)
            return;

        if (! baby.tocava)
            engine.scratchMove (0.0);       // segura o disco parado

        // babyPorBatida vai e voltas por batida; a ida chega a 40% do periodo (pico ~1,3x a velocidade).
        const auto& grade = engine.getBeats();
        const double batida = grade.known() ? grade.period() / juce::jmax (0.1, engine.getTempoRatio()) : 0.5;
        baby.periodo = batida / juce::jmax (0.25, babyPorBatida);
        baby.amplitude = 0.4 * baby.periodo * juce::jmax (0.1, engine.getTempoRatio());
        baby.feito = 0.0;
        baby.ativo = true;
        baby.startTimer (5);
        return;
    }

    if (! baby.ativo)
        return;

    baby.stopTimer();
    baby.ativo = false;
    const double passou = (juce::Time::getMillisecondCounterHiRes() - baby.desdeMs) / 1000.0;

    // Pad 7 tocando: onde a musica estaria (Slip). Pad 8, ou parado: de onde comecou.
    const double destino = (! baby.noHotCue && baby.tocava) ? baby.ancora + passou * engine.getTempoRatio() : baby.ancora;
    engine.endCensor (juce::jlimit (0.0, juce::jmax (0.0, engine.getLength() - 0.05), destino));
    refresh();
}

void DeckPanel::babyStep()
{
    // Para a frente e de volta ao ponto: deslocamento = A * sen^2 (pi t / T).
    const double t = (juce::Time::getMillisecondCounterHiRes() - baby.desdeMs) / 1000.0;
    const double s = std::sin (juce::MathConstants<double>::pi * t / baby.periodo);
    const double alvo = baby.amplitude * s * s;
    engine.scratchMove (alvo - baby.feito);
    baby.feito = alvo;
}

void DeckPanel::hotCueRelease (int index)
{
    if (slip.origem == Slip::hotCue && slip.pad == index)
        slipVolta();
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

void DeckPanel::loopResize (double factor, bool dicaAutoloop)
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
    else if (dicaAutoloop && factor < 1.0)
        announce (tr (Txt::LoopMinAutoloop, letter, sizeText()));    // pedido do DJ, 12/12
    else
        announce (tr (Txt::LoopLimit, letter, sizeText()));

    refresh();
}

// Knob de baixo 4 da CMD DV-1 (0.77, decisao do DJ em 09/12: como no rekordbox, so na DV-1): o loop ligado
// anda o proprio tamanho. Fala so com o deck parado (tocando, o som ja mostra), como o Beat Jump.
void DeckPanel::loopMove (int direction)
{
    LoopLog log (*this, direction > 0 ? "MOVER O LOOP PARA A FRENTE" : "MOVER O LOOP PARA TRAS");
    if (! engine.isLoaded())
        return;

    auto& loop = engine.getLoop();

    if (! loop.isActive())
    {
        announce (tr (Txt::NoLoopOn, letter));
        return;
    }

    if (! loop.shift (direction * loop.length()))
    {
        announce (tr (Txt::LoopMoveLimit, letter));
        return;
    }

    refresh();

    if (! engine.isPlaying())
        announce (tr (direction > 0 ? Txt::LoopMovedForward : Txt::LoopMovedBack, letter));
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
        announce (textoSemBpm());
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

double DeckPanel::rollPosicaoReal() const
{
    const double passou = (juce::Time::getMillisecondCounterHiRes() - roll.desdeMs) / 1000.0;
    return roll.inicio + passou * engine.getTempoRatio();
}

void DeckPanel::loopRoll (bool down, double beats)
{
    auto& loop = engine.getLoop();
    const auto& grade = engine.getBeats();

    if (down)
    {
        // Como no Serato: com o deck parado, o roll nao faz nada.
        if (! engine.isLoaded() || ! engine.isPlaying() || beats <= 0.0)
            return;

        const bool trocaDePad = roll.ativo;

        if (! roll.ativo)
        {
            roll.ativo = true;
            roll.inicio = engine.getPosition();
            roll.desdeMs = juce::Time::getMillisecondCounterHiRes();
            roll.tinhaLoop = loop.isActive();
            roll.loopIni = roll.tinhaLoop ? loop.loopStart() : 0.0;
            roll.loopFim = roll.tinhaLoop ? loop.loopEnd() : 0.0;
        }

        roll.beats = beats;

        // Sem BPM, conta como 120 BPM. Com o grid, o trecho comeca na "casa" do tamanho do roll em que a musica
        // esta (1/4 de batida comeca num quarto de batida), como no Serato: a repeticao fica no tempo.
        const double periodo = grade.known() ? grade.period() : 0.5;
        const double tamanho = beats * periodo;
        const double real = trocaDePad ? rollPosicaoReal() : roll.inicio;
        double inicio = real;

        if (grade.known())
            inicio = grade.anchor + std::floor ((real - grade.anchor) / tamanho + 1e-9) * tamanho;

        inicio = juce::jmax (0.0, inicio);
        LoopLog log (*this, "LOOP ROLL " + juce::String (beats, 4) + " BATIDAS");

        // Primeiro pad: o trecho em que a musica ja esta, repete quando chegar no fim (sem pulo).
        // Trocando de pad (ou com um loop repetindo da memoria): vai para o trecho novo na hora.
        loop.activate (inicio, inicio + tamanho, false, trocaDePad || loop.isRepeating(), DeckLoop::minRollSeconds);
        refresh();
        return;
    }

    // Soltou um pad que ja nao e o do roll (dois pads ao mesmo tempo): vale o ultimo.
    if (! roll.ativo || std::abs (beats - roll.beats) > 1e-9)
        return;

    roll.ativo = false;
    LoopLog log (*this, "LOOP ROLL SOLTO");
    double destino = rollPosicaoReal();

    // Havia um loop antes do roll: a musica "estaria" dando voltas nele.
    if (roll.tinhaLoop && roll.loopFim - roll.loopIni > 0.0 && destino >= roll.loopFim)
        destino = roll.loopIni + std::fmod (destino - roll.loopIni, roll.loopFim - roll.loopIni);

    destino = juce::jlimit (0.0, juce::jmax (0.0, engine.getLength() - 0.05), destino);
    engine.setPosition (destino);

    if (roll.tinhaLoop)
        loop.activate (roll.loopIni, roll.loopFim, false, false);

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
        // 0.75-beta5 (teste do DJ, 06/12, Mixtrack Pro): A e L ainda mandavam usar o tap com a
        // analise rodando. A beta1 tinha corrigido as outras falas, mas nao esta.
        announce (textoSemBpm());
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

    // Sem aviso falado de fabrica (como no MallMuzik): o metronomo no fone ja mostra o resultado. Com a caixa da guia
    // Avisos (0.81-beta3, pedido do DJ), o NVDA fala o BPM 1 segundo depois da ultima batida.
    if (Settings::speakTapBpm())
    {
        const int vez = ++tapFalaVez;
        juce::Component::SafePointer<DeckPanel> eu (this);

        Queda::depois (1000, "Deck: fala o BPM do Tap", [eu, vez]
        {
            if (eu != nullptr && eu->tapFalaVez == vez)
                announce (tr (Txt::TapBpmFalado, Beats::bpmText (eu->engine.currentBpm()), eu->letter));
        });
    }
}

void DeckPanel::scaleBpm (double factor)
{
    auto b = engine.getBeats();

    if (! b.known())
    {
        if (Settings::speakBpmNotices())
            announce (textoSemBpm());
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
        announce (textoSemBpm());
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
        announce (engine.isLoaded() ? textoSemBpm() : tr (Txt::Empty, name));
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
        announce (engine.isLoaded() ? textoSemBpm() : tr (Txt::Empty, name));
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
            announce (textoSemBpm());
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
            announce (textoSemBpm());
        return;
    }

    const bool on = ! engine.isMetronomeOn();
    engine.setMetronome (on);

    juce::String s = tr (on ? Txt::MetronomeOn : Txt::MetronomeOff, letter);

    if (on && ! hasHeadphoneOutput)
        s << tr (Txt::MetronomeNoPhones);

    announce (s);
}

namespace
{
    /** A distancia mais curta ate a batida: entre -meia e +meia batida (o Mixxx faz o mesmo). Ate a
        teste28 a trava subtraia o ajuste do jog sem dar a volta: com um ajuste guardado perto de meia
        batida, ela escolhia o caminho longo (+406,9 ms em vez de uns -62 ms, 24/11 as 17:40:22). */
    double caminhoCurto (double x, double periodo)
    {
        if (periodo <= 0.0)
            return x;

        x = std::fmod (x, periodo);

        if (x > periodo / 2.0)   x -= periodo;
        if (x < -periodo / 2.0)  x += periodo;

        return x;
    }
}

void DeckPanel::syncTo (const DeckEngine& other, const juce::String& otherLetter)
{
    glideStartMs = -1.0;
    const auto mine = engine.getBeats();

    if (! engine.isLoaded() || ! mine.known())
    {
        if (Settings::speakBpmNotices())
            announce (textoSemBpm());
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
        if (std::abs (percentFor (target)) > tempoRangePercent && std::abs (percentFor (target * f)) < std::abs (percentFor (target)))
            target *= f;

    const double pct = percentFor (target);
    setSliderQuietly (tempoSlider, juce::jlimit (-tempoRangePercent, tempoRangePercent, pct));

    // Batidas alinhadas: os bumbos das duas faixas caem juntos. Com o deck parado, a agulha fica onde o
    // DJ deixou (modelo do Mixxx, teste29): o encaixe vem no Play, no tempo do outro deck. Ate a teste28
    // o Sync com o deck parado ja recuava a agulha (as 17:39:31 de 24/11, -188,8 ms com o B no inicio).
    const double scale = other.currentBpm() > 0.0 ? target / other.currentBpm() : 1.0;   // 2 = esta faixa no dobro do BPM da outra

    // Tocando, com o outro tocando: pula na hora para o tempo do outro, pelo caminho mais curto (no
    // maximo meia batida), como o Mixxx faz ao ligar o Sync (decisao do DJ, 24/11, teste29). Ate a
    // teste28 alcancava aos poucos, em ate 3 s, com as batidas desencontradas nesse tempo.
    if (engine.isPlaying() && ! engine.isStartPending() && other.isPlaying() && ! other.isStartPending())
    {
        const double periodo = mine.period();
        const double shift = caminhoCurto (beatPhaseOffset (other, scale), periodo);
        double onde = engine.getPosition() + shift;

        if (onde < 0.0)
            onde += periodo;

        engine.stopCatchUp();
        engine.setPosition (onde);
        SlowLog::noteSync (letter == "A" ? 0 : 1, "Sync ligado: pulou " + SlowLog::decimal (shift * 1000.0, 1)
                           + " ms para o tempo do outro deck");
    }

    // Parado: o encaixe e refeito na hora do Play (o melhor jeito: Sync antes de soltar a faixa).
    syncArmedWith = engine.isPlaying() ? nullptr : &other;
    syncArmedScale = scale;

    // E fica travado: segue o tempo do outro e mantem as batidas juntas (as faixas nao se desencontram
    // com o tempo, mesmo com um grid um pouquinho diferente da musica).
    if (std::abs (pct) <= 8.0)
        startSyncLock (other, scale);
    else
        dropSyncLock ("o outro deck esta fora da faixa do fader");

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

    setPositionInTime (engine.getPosition() + seconds, "Beat Jump");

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
        // Faixa nova desliga o Sync, sem opcao no Config (decisao do DJ, 26/11, 0.74-alpha4). Antes a
        // trava ja caia na conferida seguinte, mas calada: em 26/11 as 13:11 o DJ percebeu so pelo
        // BPM, e o Shift+F2 nao dizia nada. Vale para os dois lados: o deck que seguia esta faixa
        // tambem solta (ela nao e mais a musica que ele seguia).
        juce::String syncAntes;

        if (lockWith != nullptr || syncArmedWith != nullptr)
        {
            syncAntes = "Sync deste deck desligado";
            dropSyncLock ("faixa nova neste deck");
        }

        syncArmedWith = nullptr;

        if (const auto soltou = soltaQuemMeSegue ("faixa nova no deck " + letter + ", que ele seguia"); soltou.isNotEmpty())
            syncAntes << (syncAntes.isEmpty() ? "" : "; ") << soltou;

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

                if (Settings::keyFormat() != 0)
                    announce (safe->name + ":" + safe->keyText().fromFirstOccurrenceOf (".", false, false), false);
            });
        }

        applyTempoOnLoad();

        // Toda faixa carregada fica no Shift+F2 (alpha4): sem isso, no diagnostico de 26/11 nao dava
        // para saber qual faixa estava em cada deck na hora de cada Play com Sync.
        {
            juce::String t;
            t << "Deck " << letter << ": " << file.getFileName() << ", ";

            if (engine.getBeats().known())
                t << "BPM " << SlowLog::decimal (engine.getBeats().bpm, 2)
                  << (engine.getBeats().fromTap ? " (ajustado)" : " (da analise)");
            else
                t << "BPM ainda sem analise";

            t << ", tempo em " << SlowLog::decimal (tempoSlider.getValue(), 2) << "%, "
              << (syncAntes.isNotEmpty() ? syncAntes : juce::String ("Sync nao estava ligado"));
            SlowLog::noteLoad (t);
        }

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
                    safe->bpmFalhouPara = file;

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

juce::String DeckPanel::textoSemBpm() const
{
    // 0.75 (pedido do DJ): enquanto a analise roda, "BPM em analise"; so depois que ela terminou
    // sem achar o BPM e que vale a dica do tap.
    return engine.isLoaded() && bpmFalhouPara == engine.getFile()
               ? tr (Txt::BpmNaoDetectado, name)
               : tr (Txt::BpmEmAnalise, name);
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

    // Play com a faixa nova ainda a caminho (0.81-beta6): espera ela entrar e toca a nova. Antes tocava
    // a faixa antiga, e o LOAD que chegava depois era recusado por o deck estar tocando. Um segundo
    // Play nesse meio tempo desiste.
    if (pendingLoad != juce::File())
    {
        playWhenLoaded = ! playWhenLoaded;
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

        // Com Sync (seguindo o outro deck ou mandando nele), o Play sai no tempo das batidas do outro,
        // sempre (modelo do Mixxx, teste29). O ajuste fino que o DJ fez no jog continua valendo
        // (decisao do DJ, 24/11, teste26).
        startInTime ("no Play");
        syncArmedWith = nullptr;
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
        // A previa do Cue serve para ouvir o ponto: sai na hora, do ponto exato, mesmo com Sync
        // (decisao do DJ, 24/11 a noite, 0.74-alpha2; na alpha1 ela esperava ou avancava ate meia
        // batida). Ao soltar, volta exatamente ao ponto do Cue, sem nenhuma correcao.
        engine.stopCatchUp();
        lockFixStartMs = -1.0;
        stopLeaderFix();
        engine.play();

        // Previa no deck que manda, com o outro tocando travado nele: quem se acerta e este (alpha3).
        if (outroPainel != nullptr && outroPainel->lockWith == &engine)
            outroPainel->beginLeaderFix();

        if (lockWith != nullptr || syncArmedWith != nullptr)
            SlowLog::noteSync (letter == "A" ? 0 : 1, "previa do Cue: saiu na hora, do ponto exato");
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
    engine.setSyncAdjust (0.0);
    lockFixStartMs = -1.0;
    updatePlayButton();
    refresh();
}

void DeckPanel::seek (double deltaSeconds)
{
    if (! engine.isLoaded())
        return;

    setPositionInTime (engine.getPosition() + deltaSeconds, "procurar");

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

    setSliderQuietly (tempoSlider, juce::jlimit (-tempoRangePercent, tempoRangePercent, pct));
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

    nudgeTempo (juce::jlimit (-tempoRangePercent, tempoRangePercent, querida) - tempoSlider.getValue());
}

juce::String DeckPanel::soltaQuemMeSegue (const juce::String& motivo)
{
    // O outro deck seguia este (Sync dele ligado neste): solta, sem mexer no tempo dele.
    if (outroPainel == nullptr || (outroPainel->lockWith != &engine && outroPainel->syncArmedWith != &engine))
        return {};

    outroPainel->dropSyncLock (motivo);
    outroPainel->syncArmedWith = nullptr;
    return "soltou o Deck " + outroPainel->letter + ", que o seguia";
}

bool DeckPanel::soltarParaGravar (const juce::File& f)
{
    if (engine.isPlaying() || ! engine.isLoaded() || engine.getFile() != f)
        return false;

    recargaArquivo = f;
    recargaPosicao = engine.getPosition();
    recargaCue = engine.getCuePoint();
    engine.unload();        // calado: o recarregar vem logo em seguida
    return true;
}

bool DeckPanel::recarregar()
{
    juce::File f;
    double posicao = 0.0, cuePoint = 0.0;

    if (recargaArquivo != juce::File())
    {
        f = recargaArquivo;
        posicao = recargaPosicao;
        cuePoint = recargaCue;
        recargaArquivo = juce::File();
    }
    else
    {
        if (engine.isPlaying() || ! engine.isLoaded())
            return false;

        f = engine.getFile();
        posicao = engine.getPosition();
        cuePoint = engine.getCuePoint();
    }

    if (! loadFile (f))
        return false;

    engine.setPosition (posicao);
    engine.setCuePoint (cuePoint);
    SlowLog::noteLoad ("Deck " + letter + ": faixa recarregada depois do editor de tags (" + f.getFileName() + ")");
    refresh();
    return true;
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
        // Sem faixa, nao ha Sync: solta este deck e o outro que o seguia, e anota em "Faixas
        // carregadas" (beta2). No diagnostico de 27/11 o Ctrl+U soltou o B so com "uma das faixas
        // mudou", e a linha do A nao dizia nada.
        juce::String t;
        t << "Deck " << letter << ": disco tirado (" << engine.getFile().getFileName() << ")";

        if (lockWith != nullptr || syncArmedWith != nullptr)
        {
            dropSyncLock ("disco tirado deste deck");
            t << ", Sync deste deck desligado";
        }

        syncArmedWith = nullptr;

        if (const auto soltou = soltaQuemMeSegue ("o deck " + letter + ", que ele seguia, ficou sem faixa"); soltou.isNotEmpty())
            t << ", " << soltou;

        SlowLog::noteLoad (t);
        engine.unload();
        waveform.clear();
        trackLabel.setText (tr (Txt::NoTrackLoaded), juce::dontSendNotification);
        timeLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
        repaint (timeLabel.getBounds());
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

bool DeckPanel::eqSemEfeito() const
{
    // Stems (decisao do DJ, 28/11): no modo Stems, com a faixa na fila, o EQ fica sem efeito; assim
    // um knob que cortava agudo nao passa de repente a cortar a voz quando os stems ficam prontos.
    return Stems::modoStems().load() && engine.getStemsPreparando() && ! engine.stemsProntos();
}

void DeckPanel::nudgeEq (DeckEffects::Band band, int direction)
{
    if (eqSemEfeito())
        return;

    const auto value = engine.getEffects().nudgeEq (band, direction);
    updateEqLabel();

    // No modo Stems, nenhum controle fala (decisao do DJ, 28/11).
    if (! engine.eqNosStems())
        announce (tr (Txt::EqValue, DeckEffects::nameOf (band), letter, value));
}

void DeckPanel::resetEq()
{
    if (eqSemEfeito())
        return;

    engine.getEffects().resetEq();
    updateEqLabel();

    if (! engine.eqNosStems())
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

void DeckPanel::filterFade (int style)
{
    auto& fx = engine.getEffects();
    const auto nome = DeckEffects::nameOf ((DeckEffects::Transition) style);

    if (fx.isFilterFading())
    {
        fx.cancelFilterFade();
        announce (style == 0 ? tr (Txt::FilterFadeCancelled, letter) : tr (Txt::TransicaoCancelada, nome, letter));
        return;
    }

    if (! engine.isPlaying())
    {
        announce (tr (Txt::DeckIdle, letter));
        return;
    }

    // 0.81-beta4: as transicoes do DJUCED (Inpulse 300, modo FX) usam o mesmo caminho do Fade com filtro.
    if (style == 0)
    {
        fx.startFilterFade();
        announce (tr (Txt::FilterFadeOn, letter));
    }
    else
    {
        fx.startTransition ((DeckEffects::Transition) style);
        announce (tr (Txt::TransicaoOn, nome, letter));
    }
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

void DeckPanel::dropSyncLock (const juce::String& why)
{
    // O Sync caindo sozinho tem que aparecer no Shift+F2 (alpha4). Em 26/11 as 13:11 o diagnostico
    // dizia "nenhum deck travado" e nada contava quando nem por que a trava tinha soltado.
    if (lockWith != nullptr && why.isNotEmpty())
        SlowLog::noteSync (letter == "A" ? 0 : 1, "desligado: " + why);

    stopLeaderFix();
    lockWith = nullptr;
    lockTakeOffset = false;
    lockFixStartMs = -1.0;
    engine.setSyncAdjust (0.0);
}

void DeckPanel::startSyncLock (const DeckEngine& other, double scale)
{
    lockWith = &other;
    lockScale = scale;
    lockMyPct = tempoSlider.getValue();
    lockTheirRatio = other.getTempoRatio();
    lockMyFile = engine.getFile();
    lockTheirFile = other.getFile();
    lockMyNudge = engine.nudgeMoves();
    lockTheirNudge = other.nudgeMoves();
    lockMyTravel = engine.nudgeTravel();
    lockTheirTravel = other.nudgeTravel();
    lastLockCheckMs = juce::Time::getMillisecondCounterHiRes();
    lockOffset = 0.0;           // o Sync acabou de encaixar: a fase a guardar e a do encaixe
    lockJogAtMs = 0.0;
    lockTakeOffset = false;
    lockFixStartMs = -1.0;
    lockFixMaxPct = 0.0;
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

double DeckPanel::inTimeShift (double myPos, bool* manda, double* theirPos) const
{
    if (manda != nullptr)
        *manda = false;

    const double nada = std::numeric_limits<double>::quiet_NaN();

    if (! engine.getBeats().known())
        return nada;

    const double periodo = engine.getBeats().period();

    // Este deck segue o outro (a trava do Sync, ou o Sync apertado fora da faixa do fader).
    const DeckEngine* with = lockWith != nullptr ? lockWith : syncArmedWith;

    if (with != nullptr)
    {
        if (! with->isPlaying() || with->isStartPending() || ! with->getBeats().known())
            return nada;

        const double scale = lockWith != nullptr ? lockScale : syncArmedScale;
        const double querida = lockWith != nullptr ? lockOffset : 0.0;
        const double la = with->getPosition();

        if (theirPos != nullptr)
            *theirPos = la;

        return caminhoCurto (beatPhaseOffsetAt (myPos, *with, la, scale) - querida, periodo);
    }

    // Este deck e o que manda, e o outro esta tocando travado nele (alternativa A, teste28): quem se
    // acerta e este, e o outro nao e mexido.
    if (outroPainel != nullptr && outroPainel->lockWith == &engine)
    {
        const auto& seguidor = *outroPainel;
        const auto& outro = seguidor.engine;

        if (! outro.isPlaying() || outro.isStartPending() || ! outro.getBeats().known())
            return nada;

        const double la = outro.getPosition();

        if (theirPos != nullptr)
            *theirPos = la;

        const double erro = seguidor.beatPhaseOffsetAt (la, engine, myPos, seguidor.lockScale)
                            - seguidor.lockOffset;
        const double escala = seguidor.lockScale > 0.0 ? seguidor.lockScale : 1.0;

        if (manda != nullptr)
            *manda = true;

        return caminhoCurto (-(erro / outro.getBeats().period()) / escala * periodo, periodo);
    }

    return nada;
}

void DeckPanel::startInTime (const char* what)
{
    // Historia: na teste29 (modelo do Mixxx) o Play com Sync saia no tempo do outro deck, avancando a
    // agulha ate meia batida; na alpha2 (opcao 1) ele esperava a batida seguinte do outro deck.
    //
    // Decisao do DJ em 25/11 (0.74-alpha3), com base no CAF-DJ para celular: o Play nunca espera e
    // nunca pula. A musica sai na hora, do ponto exato que o DJ escolheu no jog e marcou no Cue, e o
    // deck que recebeu o Play se acerta so pela velocidade (no maximo 5%, a mesma conta da trava). O
    // deck que ja estava tocando, que pode estar no ar, nunca e mexido. Pequenos deslizes o DJ corrige
    // no jog, e a trava guarda o que ele escolher. Na alpha2, apertando 5 a 35 ms depois da batida, o
    // Play ficava quase meio segundo mudo (25/11, 21:19 a 21:26: "esperou 482,6 ms"), e o Play duplo
    // que o DJ usa para chegar ao bumbo deixava de funcionar.
    bool manda = false;
    const double shift = inTimeShift (engine.getPosition(), &manda);
    engine.stopCatchUp();
    lockFixStartMs = -1.0;
    stopLeaderFix();
    engine.play();

    if (std::isnan (shift))
        return;            // sem Sync com um deck tocando: nada a acertar

    const int deck = letter == "A" ? 0 : 1;

    if (manda)
    {
        // O outro deck fica como esta; quem se acerta e este (a trava do outro faz a conta).
        outroPainel->beginLeaderFix();
        SlowLog::noteSync (deck, juce::String (what) + ": saiu na hora, do ponto exato, "
                           + SlowLog::decimal (shift * 1000.0, 1)
                           + " ms fora; este deck (o que manda) se acerta pela velocidade, o outro nao e mexido");
    }
    else
    {
        SlowLog::noteSync (deck, juce::String (what) + ": saiu na hora, do ponto exato, "
                           + SlowLog::decimal (shift * 1000.0, 1) + " ms fora"
                           + (lockWith != nullptr ? "; acerta pela velocidade" : "; sem trava (fora da faixa do fader)"));
    }
}

void DeckPanel::stopLeaderFix()
{
    if (! lockLeaderFixes)
        return;

    lockLeaderFixes = false;

    if (outroPainel != nullptr)
        outroPainel->engine.setSyncAdjust (0.0);
}

void DeckPanel::beginLeaderFix()
{
    // Chamado no painel do deck que segue, quando o deck que manda acabou de sair.
    if (lockWith == nullptr || outroPainel == nullptr || lockWith != &outroPainel->engine)
        return;

    engine.stopCatchUp();
    engine.setSyncAdjust (0.0);     // este deck (o que segue, talvez no ar) fica como esta
    lockFixStartMs = -1.0;
    lockLeaderFixes = true;
}

void DeckPanel::setPositionInTime (double target, const char* what)
{
    // Como no Mixxx: um pulo com o deck tocando (hot cue, Cue Play, procurar) ja chega no tempo do
    // outro deck. Ate a teste28 o deck chegava fora e a trava descobria o "pulo" na conferida seguinte.
    bool manda = false;
    const double shift = (engine.isPlaying() && ! engine.isStartPending()) ? inTimeShift (target, &manda)
                                                                          : std::numeric_limits<double>::quiet_NaN();

    if (std::isnan (shift))
    {
        engine.setPosition (target);
        return;
    }

    double onde = target + shift;

    if (onde < 0.0)
        onde += engine.getBeats().period();

    engine.stopCatchUp();
    lockFixStartMs = -1.0;
    stopLeaderFix();

    if (manda)
    {
        outroPainel->stopLeaderFix();       // este deck ja chega no tempo: nada a corrigir nele
        outroPainel->engine.stopCatchUp();
        outroPainel->lockFixStartMs = -1.0;
    }

    engine.setPosition (onde);
    SlowLog::noteSync (letter == "A" ? 0 : 1, juce::String (what) + ": chegou no tempo do outro deck ("
                       + SlowLog::decimal ((onde - target) * 1000.0, 1) + " ms do ponto)"
                       + (manda ? " (deck que manda; o outro nao foi mexido)" : ""));
}

void DeckPanel::updateSyncLock()
{
    if (lockWith == nullptr)
        return;

    const auto& other = *lockWith;

    // Solta: o DJ mexeu no tempo deste deck; uma das faixas mudou.
    if (std::abs (tempoSlider.getValue() - lockMyPct) > 0.02)
    {
        dropSyncLock ("o tempo deste deck foi mexido");
        return;
    }

    if (engine.getFile() != lockMyFile || other.getFile() != lockTheirFile)
    {
        dropSyncLock ("uma das faixas mudou");
        return;
    }

    if (! engine.getBeats().known() || ! other.getBeats().known())
    {
        dropSyncLock ("o grid de uma das faixas sumiu");
        return;
    }

    // O outro deck mudou de tempo: este acompanha (como o Sync dos programas de DJ).
    if (std::abs (other.getTempoRatio() - lockTheirRatio) > 1.0e-6)
    {
        const double pct = (other.getBeats().bpm * other.getTempoRatio() * lockScale / engine.getBeats().bpm - 1.0) * 100.0;

        if (std::abs (pct) > 8.0)
        {
            dropSyncLock ("o outro deck foi para um tempo fora da faixa do fader");     // nao da para acompanhar
            return;
        }

        setSliderQuietly (tempoSlider, pct);
        lockMyPct = tempoSlider.getValue();
        lockTheirRatio = other.getTempoRatio();
    }

    const double now = juce::Time::getMillisecondCounterHiRes();
    const int deck = letter == "A" ? 0 : 1;

    // O jog e o ajuste fino do DJ (como no Mixxx): com a faixa tocando, empurrando a borda do jog, o
    // ponto em que ele deixa vira a fase que a trava guarda. Vale o jog dos dois decks (decisao do DJ,
    // 24/11, teste27). Nao contam (teste29): a mao em cima do prato (scratch), o jog com a faixa parada
    // (o DJ procurando o ponto de entrada) e o toque sem giro (+1 e -1 dente). Ate a teste28 tudo isso
    // contava: as 17:39:44 de 24/11 o DJ procurou o ponto com o B parado, e a trava guardou -222,2 ms,
    // quase meia batida - o B ficou travado fora do tempo de proposito.
    const bool jogAqui = engine.nudgeMoves() != lockMyNudge;
    const bool jogLa = other.nudgeMoves() != lockTheirNudge;

    if (jogAqui || jogLa)
    {
        lockMyNudge = engine.nudgeMoves();
        lockTheirNudge = other.nudgeMoves();
        lockJogLa = jogLa && ! jogAqui;
        lockJogAtMs = now;
        lockTakeOffset = true;
        engine.stopCatchUp();       // nada de corrigir no meio do ajuste do DJ
        engine.setSyncAdjust (0.0);
        stopLeaderFix();            // nem o deck que manda: a mao do DJ manda sobre a correcao
        lockFixStartMs = -1.0;
    }

    // Mao ainda no jog (e o empurrao do jog terminando de voltar): nada de mexer no meio do ajuste.
    if (lockTakeOffset && now - lockJogAtMs < 300.0)
        return;

    // A mao saiu do jog: se girou de verdade, a fase de agora e a que o DJ escolheu.
    if (lockTakeOffset)
    {
        lockTakeOffset = false;
        const double giroAqui = engine.nudgeTravel() - lockMyTravel;
        const double giroLa = other.nudgeTravel() - lockTheirTravel;
        lockMyTravel = engine.nudgeTravel();
        lockTheirTravel = other.nudgeTravel();

        if (std::abs (giroAqui) < 1.0e-9 && std::abs (giroLa) < 1.0e-9)
        {
            SlowLog::noteSync (deck, "toque no jog sem girar: nada guardado");
        }
        else if (engine.isPlaying() && other.isPlaying() && ! engine.isScrubbing() && ! other.isScrubbing())
        {
            const auto juntas = readBothPositions (other);
            const double escolhida = beatPhaseOffsetAt (juntas.mine, other, juntas.theirs, lockScale);
            lockOffset = juce::jlimit (-0.5, 0.5, escolhida / engine.getBeats().period()) * engine.getBeats().period();
            SlowLog::noteSync (deck, juce::String ("guardou o encaixe escolhido no jog ")
                               + (lockJogLa ? "do outro deck" : "deste deck") + ": "
                               + SlowLog::decimal (lockOffset * 1000.0, 1) + " ms");
            lastLockCheckMs = now;

            if (juntas.clockMs >= 0.0)
                lockBlock = juntas.block;

            return;
        }
    }

    // Logica adaptada do Mixxx (Copyright (C) 2001-2026 Mixxx Development Team, GPL 2 ou posterior,
    // https://github.com/mixxxdj/mixxx), como a do Play no tempo (startInTime, getBeatMatchPosition).
    // Daqui para baixo, o modelo do Mixxx (bpmcontrol.cpp, calcSyncAdjustment): com os dois decks
    // tocando, a trava NUNCA pula a agulha. Ela so mexe na velocidade deste deck, de leve:
    // - menos de 1% de uma batida fora (uns 5 ms a 128 BPM): nada;
    // - mais que isso: 0,7% de velocidade para cada 1% de batida fora, no maximo 5%, sempre pelo
    //   caminho mais curto. O ajuste e refeito a cada passada da janela e some quando volta ao tempo.
    // Os pulos de agulha (Play, Cue, hot cue) ja chegam no tempo, porque e o proprio comando que se
    // acerta (startInTime, setPositionInTime). Ate a teste28 a trava adivinhava os pulos comparando as
    // posicoes a cada meio segundo, e cada adivinhacao errada virava um salto (o corte de 24/11, 17:40).
    const bool tocando = engine.isPlaying() && other.isPlaying() && ! engine.isScrubbing() && ! other.isScrubbing()
                         && ! engine.isStartPending() && ! other.isStartPending();

    if (! tocando)
    {
        engine.setSyncAdjust (0.0);
        stopLeaderFix();
        lockFixStartMs = -1.0;
        return;
    }

    // O "alcancar" do botao Sync (com hora para acabar) termina primeiro.
    if (engine.isTimedCatchUp() || now - lastLockCheckMs < 50.0)
        return;

    // So com as duas posicoes anotadas pela placa no mesmo bloco: lidas pela janela, uma logo depois
    // da outra, erravam ate 11 ms (o tamanho de um bloco) - mais que o limite de 1% da batida.
    const auto juntas = readBothPositions (other);

    if (juntas.clockMs < 0.0)
        return;

    lastLockCheckMs = now;
    lockBlock = juntas.block;

    const double periodo = engine.getBeats().period();
    const double erro = caminhoCurto (beatPhaseOffsetAt (juntas.mine, other, juntas.theirs, lockScale) - lockOffset, periodo);
    const double fracao = periodo > 0.0 ? erro / periodo : 0.0;

    // Quem corrige: este deck, ou o que manda quando foi ele que recebeu o Play (alpha3).
    const bool mandaCorrige = lockLeaderFixes && outroPainel != nullptr && lockWith == &outroPainel->engine;
    const int deckCorrige = mandaCorrige ? 1 - deck : deck;
    const juce::String quemCorrigiu = mandaCorrige ? " (o deck que manda se acertou; este nao foi mexido)" : "";

    if (std::abs (fracao) < 0.01)
    {
        if (lockFixStartMs >= 0.0 && lockFixMaxPct >= 0.5)
            SlowLog::noteSync (deckCorrige, "de volta ao tempo em " + SlowLog::decimal ((now - lockFixStartMs) / 1000.0, 1)
                               + " s, so pela velocidade (no maximo " + SlowLog::decimal (lockFixMaxPct, 1) + "%)"
                               + quemCorrigiu);

        lockFixStartMs = -1.0;
        engine.setSyncAdjust (0.0);
        stopLeaderFix();            // encaixou: daqui em diante a trava volta a cuidar deste deck
        return;
    }

    // A conta e a do deck que segue; se quem corrige e o que manda, ele anda ao contrario.
    const double pct = juce::jlimit (-5.0, 5.0, (mandaCorrige ? -70.0 : 70.0) * fracao);

    if (lockFixStartMs < 0.0)
    {
        lockFixStartMs = now;
        lockFixMaxPct = 0.0;

        // No diagnostico, so os desvios que valem a pena olhar (mais de 2% da batida, uns 9 ms).
        if (std::abs (fracao) >= 0.02)
        {
            const DeckEngine& quem = mandaCorrige ? outroPainel->engine : engine;
            SlowLog::noteSync (deckCorrige, "fora do tempo por " + SlowLog::decimal ((mandaCorrige ? -erro : erro) * 1000.0, 1)
                               + " ms" + (quem.isOnAir() ? "" : " (so no fone)")
                               + ": corrige pela velocidade, sem pular" + quemCorrigiu);
        }
    }

    lockFixMaxPct = juce::jmax (lockFixMaxPct, std::abs (pct));

    if (mandaCorrige)
    {
        engine.setSyncAdjust (0.0);
        outroPainel->engine.setSyncAdjust (pct);
    }
    else
    {
        engine.setSyncAdjust (pct);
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
    if (eqSemEfeito())
        return {};

    const auto value = engine.getEffects().setEqKnob (band, value01);
    updateEqLabel();

    // No modo Stems, nenhum controle fala (texto vazio: a controladora nao diz nada).
    if (engine.eqNosStems())
        return {};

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
    bpmFalhouPara = juce::File();
    clearTaps();
    gridShiftMs = 0.0;

    // A analise de agora ignora a tag e o que estava guardado (inclusive o tap).
    auto apply = [] (DeckPanel& panel, const TrackBeats& result)
    {
        if (! result.known())
        {
            panel.bpmFalhouPara = panel.engine.getFile();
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
        if (confirmaPerguntaDeTroca())
            return;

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

void DeckPanel::jumpToEnd()
{
    if (! engine.isLoaded())
        return;

    engine.setPosition (juce::jmax (0.0, engine.getLength() - 30.0));
    refresh();
    announce (tr (Txt::EndOfTrackJump, letter));
}

juce::String DeckPanel::cycleTempoRange()
{
    return stepTempoRange (1);
}

juce::String DeckPanel::stepTempoRange (int direction)
{
    // Ordem 8, 16, 50 (e de volta ao comeco).
    if (direction < 0)
        tempoRangePercent = tempoRangePercent < 12.0 ? 50.0 : tempoRangePercent < 30.0 ? 8.0 : 16.0;
    else
        tempoRangePercent = tempoRangePercent < 12.0 ? 16.0 : tempoRangePercent < 30.0 ? 50.0 : 8.0;

    const double agora = tempoSlider.getValue();
    tempoSlider.setRange (-tempoRangePercent, tempoRangePercent, 0.01);

    // Voltando para uma faixa menor com o tempo fora dela: o tempo encosta no limite novo.
    if (std::abs (agora) > tempoRangePercent)
        setSliderQuietly (tempoSlider, juce::jlimit (-tempoRangePercent, tempoRangePercent, agora));

    refresh();
    return tr (Txt::PitchRangeNow, juce::String ((int) tempoRangePercent), letter);
}

void DeckPanel::seekBeats (double beats)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const double period = engine.getBeats().known() ? engine.getBeats().period() : 0.5;
    seek (beats * period);
}

void DeckPanel::hotCueStep (int direction)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const double now = engine.getPosition();
    int best = -1;

    for (int i = 0; i < HotCues::count; ++i)
    {
        if (! engine.hasHotCue (i))
            continue;

        const double t = engine.getHotCue (i);

        if (direction > 0 ? t <= now + 0.05 : t >= now - 0.05)
            continue;

        if (best < 0 || (direction > 0 ? t < engine.getHotCue (best) : t > engine.getHotCue (best)))
            best = i;
    }

    if (best < 0)
    {
        announce (tr (direction > 0 ? Txt::RmxNoHotCueAfter : Txt::RmxNoHotCueBefore, letter));
        return;
    }

    const double t = engine.getHotCue (best);
    lastCalledCue = best;

    if (engine.isPlaying())
        setPositionInTime (t, "PARAM do hot cue");
    else
        engine.setPosition (t);

    warnedThirtySeconds = engine.getRemaining() <= 30.0;
    refresh();
    announce (tr (Txt::HotCueAt, best + 1, timeShort (t)));
}

void DeckPanel::stopAtCueCycle()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (engine.isPlaying() && automixing && ! Settings::autoCafCueStops())
    {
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

        updatePlayButton();
        refresh();
        announce (tr (Txt::RmxStoppedAtCue, timeShort (engine.getCuePoint())));
        return;
    }

    // Parado: onde esta a agulha? No cue (-1), num hot cue (o numero) ou fora de todos (-2).
    const double now = engine.getPosition();
    int here = std::abs (now - engine.getCuePoint()) < 0.05 ? -1 : -2;

    for (int i = 0; i < HotCues::count && here == -2; ++i)
        if (engine.hasHotCue (i) && std::abs (now - engine.getHotCue (i)) < 0.05)
            here = i;

    int next = -1;

    if (here != -2)
        for (int i = here + 1; i < HotCues::count; ++i)
            if (engine.hasHotCue (i)) { next = i; break; }

    if (next >= 0)
    {
        engine.setPosition (engine.getHotCue (next));
        refresh();
        announce (tr (Txt::HotCueAt, next + 1, timeShort (engine.getHotCue (next))));
        return;
    }

    engine.setPosition (engine.getCuePoint());
    refresh();
    announce (tr (Txt::RmxStoppedAtCue, timeShort (engine.getCuePoint())));
}

void DeckPanel::memoryStep (int direction)
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    const auto& lista = engine.getMemorias();

    if (lista.empty())
    {
        hotCueStep (direction);
        return;
    }

    const double now = engine.getPosition();
    int best = -1;

    for (int i = 0; i < (int) lista.size(); ++i)
    {
        const double t = lista[(size_t) i].inicio;

        if (direction > 0 ? t <= now + 0.05 : t >= now - 0.05)
            continue;

        if (best < 0 || (direction > 0 ? t < lista[(size_t) best].inicio : t > lista[(size_t) best].inicio))
            best = i;
    }

    if (best < 0)
    {
        announce (tr (direction > 0 ? Txt::MemoriaNenhumaDepois : Txt::MemoriaNenhumaAntes, letter));
        return;
    }

    const auto m = lista[(size_t) best];
    lastCalledMemory = best;
    auto& loop = engine.getLoop();

    if (engine.isPlaying())
    {
        setPositionInTime (m.inicio, "CUE/LOOP CALL");
    }
    else
    {
        // Parada (rekordbox): a memoria vira o ponto de cue.
        engine.setPosition (m.inicio);
        engine.setCuePoint (m.inicio);
    }

    // Memoria de loop: o loop fica pronto (parado, liga ao dar Play; tocando, ja repete no fim).
    if (m.loop())
        loop.activate (m.inicio, m.fim, false, false);

    warnedThirtySeconds = engine.getRemaining() <= 30.0;
    refresh();
    announce (tr (m.loop() ? Txt::MemoriaLoopEm : Txt::MemoriaEm, best + 1, timeShort (m.inicio)));
}

void DeckPanel::storeCallPoint()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    auto& loop = engine.getLoop();
    const bool comLoop = loop.isActive();
    const double inicio = comLoop ? loop.loopStart() : engine.getPosition();
    bool jaExistia = false;
    const int i = engine.addMemoria (inicio, comLoop ? loop.loopEnd() : -1.0, jaExistia);

    if (i < 0)
        return;

    lastCalledMemory = i;
    announce (tr (jaExistia ? (comLoop ? Txt::MemoriaLoopEm : Txt::MemoriaEm) : (comLoop ? Txt::MemoriaLoopGuardada : Txt::MemoriaGuardada),
                  i + 1, timeShort (inicio)));
    SlowLog::noteHotCue ("Deck " + letter + ", memoria " + juce::String (i + 1) + (jaExistia ? " ja existia" : " guardada")
                         + " em " + SlowLog::decimal (inicio, 3) + " s" + (comLoop ? " (loop)" : ""));
    refresh();
}

void DeckPanel::deleteCalledPoint()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (juce::isPositiveAndBelow (lastCalledMemory, (int) engine.getMemorias().size()))
    {
        engine.removeMemoria (lastCalledMemory);
        announce (tr (Txt::MemoriaApagada, lastCalledMemory + 1));
        lastCalledMemory = -1;
        refresh();
        return;
    }

    if (lastCalledCue < 0 || ! engine.hasHotCue (lastCalledCue))
    {
        announce (tr (Txt::FlxCallNothing, letter));
        return;
    }

    engine.clearHotCue (lastCalledCue);
    announce (tr (Txt::HotCueErased, lastCalledCue + 1));
    lastCalledCue = -1;
    refresh();
}

void DeckPanel::censor (bool down)
{
    if (down)
    {
        if (censura.ativa || ! engine.startCensor())
            return;

        censura.ativa = true;
        censura.inicio = engine.getPosition();
        censura.desdeMs = censura.ultimoMs = juce::Time::getMillisecondCounterHiRes();
        censura.startTimer (10);
        return;
    }

    if (! censura.ativa)
        return;

    censura.stopTimer();
    censura.ativa = false;

    // Onde a musica estaria se tivesse seguido tocando para a frente o tempo todo.
    const double passou = (juce::Time::getMillisecondCounterHiRes() - censura.desdeMs) / 1000.0;
    engine.endCensor (censura.inicio + passou * engine.getTempoRatio());
    refresh();
}

void DeckPanel::censorStep()
{
    const double agora = juce::Time::getMillisecondCounterHiRes();
    const double dt = (agora - censura.ultimoMs) / 1000.0;
    censura.ultimoMs = agora;
    engine.scratchMove (-dt * engine.getTempoRatio());      // para tras, na velocidade da musica
}

void DeckPanel::cuePlay()
{
    if (! engine.isLoaded())
    {
        announce (tr (Txt::Empty, name));
        return;
    }

    if (engine.isPlaying())
        setPositionInTime (engine.getCuePoint(), "Cue Play");
    else
        engine.setPosition (engine.getCuePoint());

    if (! engine.isPlaying())
    {
        userStopped = false;
        startInTime ("no Cue Play");
    }

    updatePlayButton();
    refresh();
}

void DeckPanel::syncOff()
{
    dropSyncLock ("pelo DJ");     // como no Mixxx: desligar o Sync apaga o ajuste do jog guardado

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

void DeckPanel::setKey (int semitones, bool speak)
{
    if (! engine.isLoaded())
    {
        if (speak)
            announce (tr (Txt::EmptyLoadFirst, name));
        return;
    }

    engine.setKeySemitones (semitones);

    if (! speak)
        return;

    const int now = engine.keySemitones();
    juce::String s = now == 0 ? tr (Txt::KeyOriginal, letter) : tr (Txt::KeyShifted, letter, signedSemitones (now));

    if (const auto k = shiftedKey (engine); k.isNotEmpty())
        s << ". " << k;

    announce (s);
}

void DeckPanel::keySync (const DeckEngine& outro)
{
    // Como o Key Sync do Serato e o sync_key do Mixxx: o tom deste deck sobe ou desce (no maximo 6 semitons)
    // ate combinar com o que o outro deck toca agora. Maior e menor relativos contam como o mesmo tom
    // (mesmo numero na roda Camelot, 8A e 8B).
    if (! engine.isLoaded())
    {
        announce (tr (Txt::EmptyLoadFirst, name));
        return;
    }

    int nota = 0, notaOutro = 0;
    bool menor = false, menorOutro = false;

    if (! outro.isLoaded() || ! Tags::keyNote (engine.getKey(), nota, menor)
        || ! Tags::keyNote (outro.getKey(), notaOutro, menorOutro))
    {
        announce (tr (Txt::KeySyncSemTom, letter));
        return;
    }

    const int maior = (nota + (menor ? 3 : 0)) % 12;                                   // o maior relativo
    const int alvo = ((notaOutro + (menorOutro ? 3 : 0) + outro.keySemitones()) % 12 + 12) % 12;
    int s = ((alvo - maior) % 12 + 12) % 12;

    if (s > 6)
        s -= 12;

    setKey (s, true);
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
    atualizaTelaMouse();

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

    // Tela leve (leitor de tela rodando, beta3): a onda do alto nao corre; so muda quando o grid muda.
    const bool andou = engine.getPosition() != gridAt && ! TelaMouse::telaLeve().load();

    if (andou || batidas.bpm != gridBpm || batidas.anchor != gridAnchor)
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
    repaint (timeLabel.getBounds());      // o tempo e desenhado pelo paint (0.75-beta5)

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

void DeckPanel::setEtiquetaStems (const juce::String& texto)
{
    if (texto == etiquetaStems.getText() && texto.isNotEmpty() == etiquetaStems.isVisible())
        return;

    const bool mudaLugar = texto.isNotEmpty() != etiquetaStems.isVisible();
    etiquetaStems.setText (texto, juce::dontSendNotification);
    etiquetaStems.setVisible (texto.isNotEmpty());

    if (mudaLugar)
        resized();
}

void DeckPanel::paint (juce::Graphics& g)
{
    // O painel e uma superficie calma; quem diz qual deck e a faixa de cor no alto e a letra.
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (palette.background);
    g.fillRoundedRectangle (r, 10.0f);

    juce::Path faixa;
    faixa.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 5.0f, 3.0f, 3.0f, true, true, false, false);
    g.setColour (palette.accent);
    g.fillPath (faixa);

    // O tempo da faixa: "1:12 / 3:35" discreto e "(faltam 2:23)" em negrito, o numero que mais
    // importa na mixagem (0.75-beta5, Be My AI).
    if (! timeLabel.getBounds().isEmpty())
    {
        const auto texto = timeLabel.getText();
        const int abre = texto.indexOfChar ('(');
        juce::AttributedString a;
        const auto fonte = juce::FontOptions (14.0f);
        a.append (abre >= 0 ? texto.substring (0, abre) : texto, fonte, Tema::nevoa);

        if (abre >= 0)
            a.append (texto.substring (abre), fonte.withStyle ("Bold"), Tema::gelo);

        a.setJustification (juce::Justification::centredLeft);
        a.setWordWrap (juce::AttributedString::none);
        a.draw (g, timeLabel.getBounds().toFloat().withTrimmedLeft (2.0f));
    }

    // O "Ajuste" do efeito num quadrinho proprio, separado dos botoes de efeito.
    if (! caixaAjuste.isEmpty())
    {
        g.setColour (Tema::fundoCtrl.withAlpha (0.7f));
        g.fillRoundedRectangle (caixaAjuste.toFloat(), 5.0f);
        g.setColour (Tema::linha);
        g.drawRoundedRectangle (caixaAjuste.toFloat().reduced (0.5f), 5.0f, 1.0f);
        g.setColour (Tema::gelo.withAlpha (0.9f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (tr (Txt::MouseAjuste), caixaAjuste.withHeight (12).translated (0, 1), juce::Justification::centred, false);
        g.setFont (juce::FontOptions (9.5f));
        for (auto [k, t] : { std::pair<juce::Slider*, Txt> { &forcaKnob, Txt::MouseForca }, { &ecoKnob, Txt::MouseEco } })
            g.drawText (tr (t), juce::Rectangle<int> (k->getBounds().getCentreX() - 22, k->getBottom(), 44, 10),
                        juce::Justification::centred, false);
    }

    // Uma faixa arrastada da biblioteca por cima: o deck acende, para quem solta saber onde vai cair.
    if (arrastandoFaixa)
    {
        g.setColour (Tema::amarelo);
        g.drawRoundedRectangle (r.reduced (1.5f), 10.0f, 3.0f);
    }
}

void DeckPanel::resized()
{
    // Tela nova (fase 1 do mouse, beta2). O que estava aqui continua aqui e na mesma ordem do Tab:
    // so mudou de lugar na tela.
    auto area = getLocalBounds().reduced (10, 8);
    area.removeFromTop (4);     // a faixa de cor do deck

    // O tempo em pe, do lado de fora: a esquerda no Deck A, a direita no Deck B.
    const bool deckA = letter == "A";
    auto pitch = deckA ? area.removeFromLeft (74) : area.removeFromRight (74);
    (deckA ? area.removeFromLeft (8) : area.removeFromRight (8));
    bendUpButton.setBounds (pitch.removeFromTop (28));
    bendDownButton.setBounds (pitch.removeFromBottom (28));
    pitch.removeFromBottom (2);
    tempoValueLabel.setBounds (pitch.removeFromBottom (22));
    pitch.reduce (0, 4);
    tempoSlider.setBounds (pitch.withSizeKeepingCentre (40, pitch.getHeight()));

    // Cabecalho: letra, nome e tempo, BPM grande, Carregar.
    auto cabeca = area.removeFromTop (52);
    titleLabel.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    titleLabel.setBounds (cabeca.removeFromLeft (36));
    cabeca.removeFromLeft (6);
    // Deck estreito (janela pequena): o Carregar e o BPM encolhem, para sobrar lugar para o nome.
    const bool estreito = cabeca.getWidth() < 380;
    const int larguraCarregar = estreito ? 82 : 96;
    loadButton.setBounds (cabeca.removeFromRight (larguraCarregar).withSizeKeepingCentre (larguraCarregar, 32));
    cabeca.removeFromRight (estreito ? 4 : 8);
    bpmLabel.setFont (juce::FontOptions (estreito ? 22.0f : 26.0f, juce::Font::bold));
    bpmLabel.setBounds (cabeca.removeFromRight (estreito ? 66 : 82));
    trackLabel.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    trackLabel.setBounds (cabeca.removeFromTop (28));
    timeLabel.setFont (juce::FontOptions (14.0f));
    timeLabel.setBounds (cabeca);

    // A faixa inteira, fininha: clicar pula para o ponto.
    area.removeFromTop (4);
    waveform.setBounds (area.removeFromTop (22));
    area.removeFromTop (8);

    // Na tela nova a onda com zoom mora no alto da janela (empilhada com a do outro deck). Se
    // ainda estiver aqui (um teste com o deck sozinho), fica escondida.
    if (gridView.getParentComponent() == this)
        gridView.setBounds ({});

    auto linha = area.removeFromTop (46);
    const int terco = (linha.getWidth() - 12) / 3;
    playButton.setBounds (linha.removeFromLeft (terco));
    linha.removeFromLeft (6);
    cueButton.setBounds (linha.removeFromLeft (terco));
    linha.removeFromLeft (6);
    syncButton.setBounds (linha);
    area.removeFromTop (6);

    linha = area.removeFromTop (30);
    keyLockButton.setBounds (linha.removeFromLeft ((linha.getWidth() - 6) / 2));
    linha.removeFromLeft (6);
    tempoZeroButton.setBounds (linha);
    area.removeFromTop (8);

    effectsLabel.setJustificationType (juce::Justification::centredLeft);
    effectsLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    {
        // A etiqueta dos stems (beta7) mora na ponta direita da linha "Efeitos", que tem espaco
        // (ao lado do tempo da faixa ela cortava o "faltam").
        auto linhaEfeitos = area.removeFromTop (18);

        if (etiquetaStems.isVisible())
            etiquetaStems.setBounds (linhaEfeitos.removeFromRight (juce::jmin (220, linhaEfeitos.getWidth() * 2 / 3)).expanded (0, 1));

        effectsLabel.setBounds (linhaEfeitos);
    }
    area.removeFromTop (2);

    // Duas fileiras (4 em cima, 3 embaixo): numa so, os nomes nao cabiam no notebook.
    constexpr int porFileira = (DeckEffects::numEffects + 1) / 2;
    auto fxCima = area.removeFromTop (28);
    area.removeFromTop (3);
    // A fileira de baixo e mais alta: no lugar vazio ao lado do Loop Out mora o "Ajuste" (0.75-beta5).
    auto fxBaixo = area.removeFromTop (40);
    const int w = fxCima.getWidth() / porFileira;

    for (int i = 0; i < DeckEffects::numEffects; ++i)
        effectButtons[i].setBounds ((i < porFileira ? fxCima : fxBaixo).removeFromLeft (w).reduced (2, 0)
                                        .withSizeKeepingCentre (w - 4, 28));

    caixaAjuste = fxBaixo.reduced (2, 0);
    {
        // "Ajuste" em cima; embaixo, cada botao giratorio com o nome logo abaixo dele.
        auto c = caixaAjuste.withTrimmedTop (11).withTrimmedBottom (10);
        const int metade = c.getWidth() / 2;
        forcaKnob.setBounds (c.removeFromLeft (metade).withSizeKeepingCentre (19, 19));
        ecoKnob.setBounds (c.withSizeKeepingCentre (19, 19));
    }

    // O EQ em texto (o NVDA le) embaixo; Tap, metade, dobro e metronomo a direita (0.75-beta5).
    area.removeFromTop (3);
    auto linhaEq = area.removeFromTop (20);
    {
        static const int larguras[botoesBpm] = { 36, 26, 28, 76 };
        for (int i = botoesBpm - 1; i >= 0; --i)
        {
            bpmButtons[i].setBounds (linhaEq.removeFromRight (larguras[i]).reduced (1, 0));
            linhaEq.removeFromRight (2);
        }
    }
    eqLabel.setJustificationType (juce::Justification::centredLeft);
    eqLabel.setFont (juce::FontOptions (12.0f));
    eqLabel.setBounds (linhaEq);

    // Fase 2 (0.75): hot cues 1 a 8 numa fileira; loops e avanco de 5 s na outra.
    area.removeFromTop (4);
    // Larguras pelo tamanho do nome: "Reloop" precisa de mais que "½" (no notebook cortava).
    auto fileira = [&area] (CafButton* botoes, int n, const float* pesos)
    {
        auto l = area.removeFromTop (26);
        float total = 0.0f;

        for (int i = 0; i < n; ++i)
            total += pesos != nullptr ? pesos[i] : 1.0f;

        const float largura = (float) l.getWidth();
        float x = (float) l.getX();

        for (int i = 0; i < n; ++i)
        {
            const float w = largura * (pesos != nullptr ? pesos[i] : 1.0f) / total;
            botoes[i].setBounds (juce::Rectangle<int> (juce::roundToInt (x), l.getY(), juce::roundToInt (w), l.getHeight()).reduced (2, 0));
            x += w;
        }

        area.removeFromTop (4);
    };

    static const float pesosLoop[botoesLoop] = { 1.3f, 1.3f, 1.4f, 0.65f, 0.75f, 1.0f, 1.0f, 1.0f };
    fileira (hotCueButtons, hotCuesNaTela, nullptr);
    fileira (loopButtons, botoesLoop, pesosLoop);
}

juce::String DeckPanel::dicaEm (juce::Point<int> ponto)
{
    // Hot cue marcado: o tempo do ponto na caixinha do mouse (0.75, Be My Eyes).
    for (int i = 0; i < hotCuesNaTela; ++i)
        if (hotCueButtons[i].getBounds().contains (ponto) && engine.hasHotCue (i))
        {
            const int s = (int) engine.getHotCue (i);
            return tr (Txt::MouseHotCueDica, i + 1, juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2));
        }

    // So para quem enxerga: o leitor de tela ja recebe o nome inteiro do rotulo.
    if (! trackLabel.getBounds().contains (ponto))
        return {};

    const auto texto = trackLabel.getText();
    const int largura = trackLabel.getWidth() - trackLabel.getBorderSize().getLeftAndRight();
    return DicaDoMouse::naoCabe (trackLabel.getFont(), texto, largura) ? texto : juce::String();
}

//==============================================================================
// Tela para o mouse (fase 1, beta2)
//==============================================================================
float DeckPanel::forcaDoEfeito() const
{
    // A forca do primeiro efeito ligado; sem nenhum, a do Eco.
    auto& fx = engine.getEffects();

    for (int i = 0; i < DeckEffects::numEffects; ++i)
        if (fx.isOn ((DeckEffects::Effect) i))
            return fx.getDepth ((DeckEffects::Effect) i);

    return fx.getDepth (DeckEffects::echo);
}

void DeckPanel::atualizaTelaMouse()
{
    // Empurrar e Frear: enquanto o botao esta apertado, empurra o andamento a cada quadro, como a
    // mao no prato. O empurrao volta sozinho quando solta (o mesmo do jog da controladora).
    if (engine.isPlaying())
    {
        if (bendUpButton.isDown())
            engine.nudge (2.5);       // como os botoes de pitch bend da controladora (0.77-beta2)
        else if (bendDownButton.isDown())
            engine.nudge (-2.5);
    }

    // Fase 4 (0.75-beta5): o metronomo aceso; a Forca e o tempo do Eco acompanham a controladora.
    if (bpmButtons[bMetronomo].getToggleState() != engine.isMetronomeOn())
        bpmButtons[bMetronomo].setToggleState (engine.isMetronomeOn(), juce::dontSendNotification);

    if (! forcaKnob.isMouseButtonDown())
        forcaKnob.setValue (forcaDoEfeito(), juce::dontSendNotification);

    if (! ecoKnob.isMouseButtonDown())
        ecoKnob.setValue (engine.getEffects().echoStep(), juce::dontSendNotification);

    const bool travado = isSyncLocked();

    if (syncButton.getToggleState() != travado)
    {
        syncButton.setToggleState (travado, juce::dontSendNotification);
        syncButton.setButtonText (tr (travado ? Txt::MouseSyncOn : Txt::MouseSync));
    }

    if (keyLockButton.getToggleState() != engine.keyLock())
        keyLockButton.setToggleState (engine.keyLock(), juce::dontSendNotification);

    // Hot cue marcado aceso; loop repetindo acende o "Loop 4" (0.75).
    for (int i = 0; i < hotCuesNaTela; ++i)
        if (hotCueButtons[i].getToggleState() != engine.hasHotCue (i))
            hotCueButtons[i].setToggleState (engine.hasHotCue (i), juce::dontSendNotification);

    const bool repetindo = engine.getLoop().isActive();

    if (loopButtons[loop4].getToggleState() != repetindo)
        loopButtons[loop4].setToggleState (repetindo, juce::dontSendNotification);

    // O tamanho real do loop enquanto ele esta ligado (0.75): "Loop 8", "Loop 2", ou em segundos
    // quando nao cai em batidas inteiras (In/Out). Desligado, volta a ser "Loop 4".
    {
        juce::String curto = tr (Txt::MouseLoop4), titulo = tr (Txt::MouseLoop4Title, letter);

        if (repetindo)
        {
            const double periodo = engine.getBeats().period();
            const double batidas = periodo > 0.0 ? engine.getLoop().length() / periodo : 0.0;

            if (batidas > 0.0 && std::abs (batidas - std::round (batidas)) < 0.05)
            {
                curto = tr (Txt::MouseLoopBatidas, juce::roundToInt (batidas));
                titulo = tr (Txt::MouseLoopBatidasTitle, juce::roundToInt (batidas), letter);
            }
            else if (batidas > 0.0 && std::abs (batidas * 4.0 - std::round (batidas * 4.0)) < 0.05)
            {
                const auto fracao = juce::String (batidas, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".").replace (".", ",");
                curto = tr (Txt::MouseLoopBatidas, fracao);
                titulo = tr (Txt::MouseLoopBatidasTitle, fracao, letter);
            }
            else
            {
                const auto seg = juce::String (engine.getLoop().length(), 1).replace (".", ",");
                curto = tr (Txt::MouseLoopSegundos, seg);
                titulo = tr (Txt::MouseLoopSegundosTitle, seg, letter);
            }
        }

        if (loopButtons[loop4].getButtonText() != curto)
        {
            loopButtons[loop4].setButtonText (curto);
            loopButtons[loop4].setTitle (titulo);
        }
    }

    const double pct = tempoSlider.getValue();
    const bool zero = std::abs (pct) < 0.005;
    const auto valor = zero ? juce::String ("0,0%") : tempoText();

    if (tempoValueLabel.getText() != valor)
        tempoValueLabel.setText (valor, juce::dontSendNotification);

    // Verde no tempo original: quem enxerga acha o 0% de longe.
    const auto cor = zero ? Tema::verde : Tema::gelo;

    if (tempoValueLabel.findColour (juce::Label::textColourId) != cor)
        tempoValueLabel.setColour (juce::Label::textColourId, cor);

    const auto b = engine.getBeats();
    const auto bpm = engine.isLoaded() && b.known() ? juce::String (engine.currentBpm(), 1).replaceCharacter ('.', ',')
                                                    : juce::String ("--");

    if (bpmLabel.getText() != bpm)
        bpmLabel.setText (bpm, juce::dontSendNotification);
}

bool DeckPanel::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("cafdj-faixa:");
}

void DeckPanel::itemDragEnter (const SourceDetails&)    { arrastandoFaixa = true;  repaint(); }
void DeckPanel::itemDragExit (const SourceDetails&)     { arrastandoFaixa = false; repaint(); }

void DeckPanel::itemDropped (const SourceDetails& d)
{
    arrastandoFaixa = false;
    repaint();

    const juce::File f (d.description.toString().fromFirstOccurrenceOf ("cafdj-faixa:", false, false));

    // O mesmo caminho do "Carregar no A/B" da biblioteca: com o deck tocando, nao carrega e avisa.
    if (f.existsAsFile())
        loadInBackground (f);
}
}
