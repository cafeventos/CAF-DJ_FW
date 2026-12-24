#include "ShowMeWindow.h"
#include "Watchdog.h"
#include "SlowLog.h"
#include "Settings.h"
#include "Speech.h"
#include "Tema.h"
#include "Theme.h"
#include "Queda.h"
#include "CaixaArquivo.h"

namespace cafdj
{
namespace
{
    /** Os tempos por foto e de transicao que o DJ escolhe nas setas (nada de digitar numero). */
    const juce::Array<double> temposPorFoto { 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 15.0 };
    const juce::Array<double> temposDaTransicao { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0 };
    // Quanto tempo a musica leva para descer no fim das fotos.
    const juce::Array<double> temposDeSaida { 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 15.0 };

    int maisPerto (const juce::Array<double>& lista, double valor)
    {
        int melhor = 0;

        for (int i = 1; i < lista.size(); ++i)
            if (std::abs (lista[i] - valor) < std::abs (lista[melhor] - valor))
                melhor = i;

        return melhor;
    }

    /** Numero falado com uma casa, com virgula: "3,4". */
    juce::String numeroFalado (double v)
    {
        return juce::String (v, v == std::floor (v) ? 0 : 1).replaceCharacter ('.', ',');
    }

    juce::StringArray segundosTexto (const juce::Array<double>& lista)
    {
        juce::StringArray s;

        for (auto v : lista)
            s.add (tr (v == 1.0 ? Txt::ShowMeSecondOption : Txt::ShowMeSecondsOption, numeroFalado (v)));

        return s;
    }

    juce::File pastaDosProjetos()
    {
        auto f = Settings::dataFolder().getChildFile ("Show Me");
        f.createDirectory();
        return f;
    }
}

//==============================================================================
// A exibicao
//==============================================================================

ShowMeScreen::ShowMeScreen (const ShowMe::Project& project, const juce::Array<Photo>& photos, ShowMeHost* host)
    : proj (project), dono (host), fotos (photos), tela (relogio, carregador)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    setTitle (tr (Txt::ShowMeTitle));
    addAndMakeVisible (tela);
    relogio.setZoom (proj.slowZoom ? 0.10 : 0.0);      // 10%: so a beiradinha da foto sai da tela no fim
    tela.setEndMessage (proj.endMessage, proj.cardStyle);
}

ShowMeScreen::~ShowMeScreen()
{
    stopTimer();

   #if JUCE_MODULE_AVAILABLE_juce_opengl
    if (video != nullptr)
        video->detach();
   #endif

    carregador.stop();
}

void ShowMeScreen::begin()
{
    if (fotos.isEmpty())
        return;

    const auto lista = ShowMe::screens();
    const int qual = ShowMe::chooseScreen (lista, proj.screenName);
    const auto area = qual >= 0 ? lista.getReference (qual).area : juce::Rectangle<int> (0, 0, 1280, 720);
    const double pixels = qual >= 0 ? lista.getReference (qual).scale : 1.0;

    setBounds (area);
    // As fotos sao preparadas no tamanho da TV em pixels de verdade (beta2): com o zoom do Windows
    // ou a interface ampliada, preparar no tamanho em pontos deixava a foto menor e esticada.
    tela.setPixelScale (pixels);
    carregador.start (fotos, (area.withZeroOrigin().toDouble() * pixels).toNearestInt());
    carregador.wantIndex (0);

    // A musica vai para o deck escolhido e toca: a mixagem continua na mao do DJ.
    if (dono != nullptr && ! proj.music.isEmpty())
    {
        musicAt = 0;
        musicPending = true;        // o Play sai quando o deck terminar de carregar
        dono->showMeLoad (proj.deck, proj.music.getReference (0));
    }

    relogio.begin (fotos, proj.secondsPerPhoto, proj.transitionSeconds,
                   juce::Time::getMillisecondCounterHiRes() / 1000.0);

   #if ! JUCE_MODULE_AVAILABLE_juce_opengl
    relogio.setZoom (0.0);      // sem a placa de video, nada de redesenhar o telao sem parar
   #endif

    // Registro de eventos do Shift+F2 (beta3): o que foi para o telao.
    SlowLog::noteEvent ("Show Me comecou: " + juce::String (fotos.size()) + " fotos, "
                        + juce::String (proj.music.size()) + " musicas, zoom "
                        + (relogio.hasZoom() ? "ligado" : "desligado") + ", "
                        + (qual >= 0 ? lista.getReference (qual).name + " " + juce::String (area.getWidth()) + "x"
                                       + juce::String (area.getHeight()) : juce::String ("tela nao achada")));

    startTimerHz (30);
    announce (tr (Txt::ShowMeKeysHelp), false);
    speakPhoto();
}

#if JUCE_MODULE_AVAILABLE_juce_opengl
void ShowMeScreen::VigiaDoVideo::newOpenGLContextCreated()
{
    // Roda na thread da placa: so guarda o nome dela, quem escreve no lentidao.txt e o timer.
    auto texto = [] (GLenum qual)
    {
        auto* s = juce::gl::glGetString (qual);
        return s != nullptr ? juce::String ((const char*) s) : juce::String ("?");
    };

    {
        const juce::ScopedLock sl (trava);
        placa = texto (juce::gl::GL_VENDOR) + ", " + texto (juce::gl::GL_RENDERER)
              + ", OpenGL " + texto (juce::gl::GL_VERSION);
    }

    abriu = true;
}
#endif

void ShowMeScreen::startVideo()
{
   #if JUCE_MODULE_AVAILABLE_juce_opengl
    if (! relogio.hasZoom() || video != nullptr)
        return;

    video = std::make_unique<juce::OpenGLContext>();
    video->setRenderer (&vigiaDoVideo);
    video->setComponentPaintingEnabled (true);
    video->setContinuousRepainting (false);     // so quando o timer pede (repaint)
    // A foto vira textura na placa uma vez so. O padrao do JUCE guarda 8 MB, e uma foto de
    // 1920 por 1080 tem 8,3 MB: sem isto, cada quadro mandaria a foto inteira de novo.
    video->setImageCacheSize ((size_t) 64 * 1024 * 1024);
    video->attachTo (tela);
    videoDesde = juce::Time::getMillisecondCounterHiRes();
    tela.repaint();
   #endif
}

void ShowMeScreen::resized()
{
    tela.setBounds (getLocalBounds());
}

void ShowMeScreen::timerCallback()
{
    const int antes = relogio.index();
    relogio.update (juce::Time::getMillisecondCounterHiRes() / 1000.0);

    if (relogio.index() != antes)
    {
        carregador.wantIndex (relogio.index());
        speakPhoto();
    }

    // A musica pedida acabou de carregar (o deck carrega em segundo plano): agora sim, Play.
    if (dono != nullptr && musicPending && juce::isPositiveAndBelow (musicAt, proj.music.size())
        && dono->showMeLoaded (proj.deck, proj.music.getReference (musicAt)))
    {
        musicPending = false;

        if (! dono->showMeIsPlaying (proj.deck))
            dono->showMePlay (proj.deck);
    }

    // A faixa acabou sozinha e a trilha tem mais: entra a proxima, sem o DJ ter que fazer nada.
    if (dono != nullptr && ! musicPending && musicAt + 1 < proj.music.size()
        && dono->showMeTrackEnded (proj.deck))
    {
        ++musicAt;
        musicPending = true;
        dono->showMeLoad (proj.deck, proj.music.getReference (musicAt));
    }

    // A trilha acabou e ainda ha fotos no ar: o DJ precisa saber, porque ele nao ve o telao e o
    // silencio pode ser dele ter esquecido de por musica, ou da trilha ser curta demais.
    if (dono != nullptr && ! musicOver && ! proj.music.isEmpty() && ! relogio.finished()
        && musicAt + 1 >= proj.music.size() && dono->showMeTrackEnded (proj.deck))
    {
        musicOver = true;
        announce (tr (Txt::ShowMeMusicOver, juce::String (relogio.count() - relogio.index() - 1)), false);
    }

    // Chegando ao fim das fotos: a musica desce para acabar junto com a ultima. Numa retrospectiva
    // a trilha foi montada para aquelas fotos, e o silencio no fim faz parte da peca.
    if (dono != nullptr && ! relogio.isPaused())
    {
        const double falta = relogio.remainingSeconds();

        switch (ShowMe::musicStep (falta, proj.fadeOutSeconds, fadeDone))
        {
            case ShowMe::MusicStep::fadeOut:
                fadeDone = true;
                dono->showMeFadeOut (proj.deck, juce::jmax (0.5, falta));
                break;

            case ShowMe::MusicStep::bringBack:      // o DJ voltou fotos com a seta
                fadeDone = false;
                dono->showMeFadeCancel (proj.deck);
                break;

            case ShowMe::MusicStep::nothing:
                break;
        }
    }

    // Acabaram as fotos. A musica NAO para: o deck e do DJ, e parar o som dele na festa por conta
    // propria seria o pior que este programa podia fazer. O que acontece com a tela e escolha dele.
    if (relogio.finished() && ! endDone)
    {
        endDone = true;

        if (proj.atEnd == 1)
        {
            relogio.restart (juce::Time::getMillisecondCounterHiRes() / 1000.0);
            carregador.wantIndex (0);
            endDone = false;
            fadeDone = false;
            announce (tr (Txt::ShowMeRepeating), false);
        }
        else
        {
            if (proj.atEnd == 2)
                tela.setBlack (true);

            announce (tr (proj.fadeOutSeconds > 0.0 ? Txt::ShowMeEndedWithMusic : Txt::ShowMeEnded), false);
        }
    }

    // Redesenhar o telao e caro: numa TV de 1920 por 1080 cada quadro e uma imagem de 8 MB, e
    // durante a dissolvida sao duas, misturadas. Fazer isso 30 vezes por segundo com a foto parada
    // na tela chegou a travar a janela do CAF-DJ (73 segundos, num teste de verdade). Agora so se
    // desenha quando a imagem muda: na troca de foto, durante a dissolvida, e quando a foto que
    // faltava fica pronta.
    const bool dissolvendo = relogio.fade() < 1.0;
    const bool chegou = carregador.ready (relogio.index()) != lastReady;

   #if JUCE_MODULE_AVAILABLE_juce_opengl
    // A placa de video nao abriu, ou abriu e nao desenhou nenhum quadro em 2 s: desliga o zoom
    // nesta exibicao (o telao volta a ser desenhado pelo processador, so na troca de foto, como
    // antes) e anota, para o DJ saber por que o zoom sumiu. Abrir sem desenhar era o telao preto.
    if (video != nullptr && ! videoAnotado
        && juce::Time::getMillisecondCounterHiRes() - videoDesde > 2000.0)
    {
        videoAnotado = true;
        juce::String placa;

        {
            const juce::ScopedLock sl (vigiaDoVideo.trava);
            placa = vigiaDoVideo.placa;
        }

        const int quadros = vigiaDoVideo.quadros.load();

        if (! vigiaDoVideo.abriu.load() || quadros == 0)
        {
            video->detach();
            video.reset();
            relogio.setZoom (0.0);
            SlowLog::write (juce::String ("Show Me: a placa de video (OpenGL) ")
                                + (vigiaDoVideo.abriu.load() ? "abriu mas nao desenhou nenhum quadro" : "nao abriu")
                                + "; zoom lento desligado nesta exibicao"
                                + (placa.isNotEmpty() ? " (" + placa + ")" : juce::String()), 2000.0);
            SlowLog::noteEvent (juce::String ("Show Me: zoom desligado, a placa de video ")
                                + (vigiaDoVideo.abriu.load() ? "abriu mas nao desenhou" : "nao abriu")
                                + (placa.isNotEmpty() ? " (" + placa + ")" : juce::String()));
            tela.repaint();
        }
        else
        {
            SlowLog::write ("Show Me: zoom lento pela placa de video, " + juce::String (quadros)
                                + " quadros nos primeiros 2 s (" + placa + ")", 2000.0);
            SlowLog::noteEvent ("Show Me: zoom pela placa de video, " + juce::String (quadros)
                                + " quadros nos primeiros 2 s (" + placa + ")");
        }
    }
   #endif

    // O zoom anda o tempo todo enquanto a foto esta no ar; a mensagem final surge aos poucos.
    const bool zoomAndando = relogio.hasZoom() && ! relogio.isPaused() && ! tela.isBlack() && ! relogio.finished();
    const double alfa = proj.endMessage.trim().isNotEmpty() ? relogio.endMessageAlpha() : 0.0;
    const bool mensagemMudou = alfa != lastAlpha;

    if (relogio.index() != lastPainted || dissolvendo || chegou || zoomAndando || mensagemMudou)
    {
        lastAlpha = alfa;
        lastPainted = relogio.index();
        lastReady = carregador.ready (relogio.index());
        tela.repaint();
    }
}

void ShowMeScreen::speakPhoto()
{
    if (! proj.speakNames || relogio.index() == lastSpoken)
        return;

    lastSpoken = relogio.index();
    announce (ShowMe::rowText (fotos, relogio.index()), false);
}

void ShowMeScreen::speakWhere()
{
    announce (relogio.positionText(), false);
}

bool ShowMeScreen::keyPressed (const juce::KeyPress& key)
{
    const double agora = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const int code = key.getKeyCode();

    if (code == juce::KeyPress::escapeKey)
    {
        if (onFinish != nullptr)
            onFinish();

        return true;
    }

    if (code == juce::KeyPress::spaceKey)
    {
        const bool voltando = relogio.isPaused();

        if (voltando)
            relogio.resume (agora);
        else
            relogio.pause (agora);

        // A musica para junto: numa retrospectiva as fotos e a trilha sao a mesma peca, e pausar
        // so a imagem nao faz sentido nenhum.
        if (dono != nullptr && ! proj.music.isEmpty())
            dono->showMePauseMusic (proj.deck, ! voltando);

        announce (tr (voltando ? Txt::ShowMeResumed : Txt::ShowMePaused), false);
        return true;
    }

    if (code == juce::KeyPress::rightKey || code == juce::KeyPress::downKey)
    {
        relogio.next (agora);
        carregador.wantIndex (relogio.index());
        speakWhere();
        return true;
    }

    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::upKey)
    {
        relogio.previous (agora);
        carregador.wantIndex (relogio.index());
        speakWhere();
        return true;
    }

    if (key.getTextCharacter() == 'b' || key.getTextCharacter() == 'B')
    {
        tela.setBlack (! tela.isBlack());
        announce (tr (tela.isBlack() ? Txt::ShowMeBlackOn : Txt::ShowMeBlackOff), false);
        return true;
    }

    if (key.getTextCharacter() == 'f' || key.getTextCharacter() == 'F')
    {
        speakWhere();
        return true;
    }

    // O resto das teclas vale no CAF-DJ como sempre: com as fotos no ar o DJ continua mixando
    // de teclado (Q, W, P, O, os modos...), sem precisar sair da exibicao.
    return dono != nullptr && dono->showMeKey (key);
}

//==============================================================================
// A janela do Show Me
//==============================================================================

ShowMeWindow::ShowMeWindow (ShowMeHost* host)
    : dono (host),
      pageBox (tr (Txt::ShowMePage)), screenBox (tr (Txt::ShowMeScreenBox)),
      timeBox (tr (Txt::ShowMeTimeBox)), fadeBox (tr (Txt::ShowMeFadeBox)),
      endBox (tr (Txt::ShowMeAtEndBox)), outBox (tr (Txt::ShowMeFadeBoxOut)),
      deckBox (tr (Txt::ShowMeDeckBox)), styleBox (tr (Txt::ShowMeCardStyle)),
      namesBox (tr (Txt::ShowMeSpeakNames)), zoomBox (tr (Txt::ShowMeSlowZoom)),
      folderButton (tr (Txt::ShowMeFolderButton)), addButton (tr (Txt::ShowMeAddMusic)),
      fitButton (tr (Txt::ShowMeFitButton)), extendButton (tr (Txt::ShowMeExtendButton)),
      openButton (tr (Txt::ShowMeOpenProject)), saveButton (tr (Txt::ShowMeSaveProject)),
      startButton (tr (Txt::ShowMeStartButton)), closeButton (tr (Txt::ShowMeCloseButton))
{
    setTitle (tr (Txt::ShowMeTitle));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setSize (760, 650);     // 650 (beta1): a pagina Exibicao ganhou o zoom, a mensagem final e o estilo dela

    pageBox.setOptions ({ tr (Txt::ShowMePagePhotos), tr (Txt::ShowMePageShow), tr (Txt::ShowMePageMusic) }, 0);
    pageBox.onChange = [this] { showPage ((Page) pageBox.getSelectedIndex(), true); };
    addAndMakeVisible (pageBox);

    telas = ShowMe::screens();
    juce::StringArray nomesDasTelas;

    for (int i = 0; i < telas.size(); ++i)
        nomesDasTelas.add (ShowMe::screenText (telas, i));

    screenBox.setOptions (nomesDasTelas, juce::jmax (0, ShowMe::chooseScreen (telas, proj.screenName)));
    screenBox.onChange = [this] { applyFromControls(); };
    addChildComponent (screenBox);

    temposNaCaixa = temposPorFoto;
    timeBox.setOptions (segundosTexto (temposNaCaixa), maisPerto (temposNaCaixa, proj.secondsPerPhoto));
    timeBox.onChange = [this] { applyFromControls(); };
    addChildComponent (timeBox);

    fadeBox.setOptions (segundosTexto (temposDaTransicao), maisPerto (temposDaTransicao, proj.transitionSeconds));
    fadeBox.onChange = [this] { applyFromControls(); };
    addChildComponent (fadeBox);

    juce::StringArray baixar { tr (Txt::ShowMeFadeNone) };
    baixar.addArray (segundosTexto (temposDeSaida));
    outBox.setOptions (baixar, maisPerto (temposDeSaida, proj.fadeOutSeconds) + (proj.fadeOutSeconds > 0.0 ? 1 : 0));
    outBox.onChange = [this] { applyFromControls(); };
    addChildComponent (outBox);

    endBox.setOptions ({ tr (Txt::ShowMeAtEndHold), tr (Txt::ShowMeAtEndRepeat), tr (Txt::ShowMeAtEndBlack) }, proj.atEnd);
    endBox.onChange = [this] { applyFromControls(); };
    addChildComponent (endBox);

    deckBox.setOptions ({ tr (Txt::ShowMeDeckOption, "A"), tr (Txt::ShowMeDeckOption, "B") }, proj.deck);
    deckBox.onChange = [this] { applyFromControls(); };
    addChildComponent (deckBox);

    namesBox.setTitle (tr (Txt::ShowMeSpeakNames));
    namesBox.onClick = [this] { applyFromControls(); };
    addChildComponent (namesBox);

    // Zoom lento e mensagem final (0.74-beta1).
    zoomBox.setTitle (tr (Txt::ShowMeSlowZoom));
    zoomBox.setToggleState (proj.slowZoom, juce::dontSendNotification);
    zoomBox.onClick = [this] { applyFromControls(); };
    addChildComponent (zoomBox);

    messageLabel.setText (tr (Txt::ShowMeEndMessage), juce::dontSendNotification);
    messageLabel.setColour (juce::Label::textColourId, Tema::nevoa);
    messageLabel.setFont (Tema::fonte (15.0f));
    messageLabel.setJustificationType (juce::Justification::centredRight);
    addChildComponent (messageLabel);
    messageEditor.setTitle (tr (Txt::ShowMeEndMessage));
    messageEditor.setFont (Tema::fonte (17.0f));
    messageEditor.setColour (juce::TextEditor::backgroundColourId, Tema::fundoCtrl);
    messageEditor.setColour (juce::TextEditor::textColourId, Tema::gelo);
    messageEditor.setColour (juce::TextEditor::outlineColourId, Tema::linha);
    messageEditor.setColour (juce::TextEditor::focusedOutlineColourId, Tema::amarelo);
    messageEditor.setColour (juce::TextEditor::highlightColourId, Tema::amarelo);
    messageEditor.setText (proj.endMessage, juce::dontSendNotification);
    messageEditor.onTextChange = [this] { applyFromControls(); };
    addChildComponent (messageEditor);

    // Estilo da mensagem final: a cor da faixa e os enfeites (na ordem de ShowMe::CardStyle).
    styleBox.setOptions ({ tr (Txt::ShowMeCardSimple), tr (Txt::ShowMeCardHearts), tr (Txt::ShowMeCardStars),
                           tr (Txt::ShowMeCardBalloons), tr (Txt::ShowMeCardGraduation), tr (Txt::ShowMeCardWedding) },
                         proj.cardStyle);
    styleBox.onChange = [this] { applyFromControls(); };
    addChildComponent (styleBox);
    styleLabel.setText (tr (Txt::ShowMeCardStyle), juce::dontSendNotification);
    styleLabel.setColour (juce::Label::textColourId, Tema::nevoa);
    styleLabel.setFont (Tema::fonte (15.0f));
    styleLabel.setJustificationType (juce::Justification::centredRight);
    addChildComponent (styleLabel);

    folderLabel.setText (tr (Txt::ShowMeFolderNone), juce::dontSendNotification);
    folderLabel.setColour (juce::Label::textColourId, Tema::gelo);
    folderLabel.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    addChildComponent (folderLabel);

    warningLabel.setColour (juce::Label::textColourId, Tema::amarelo);
    warningLabel.setFont (juce::FontOptions (16.0f));
    addChildComponent (warningLabel);

    list.setTitle (tr (Txt::ShowMePhotoList));
    list.setRowHeight (26);
    list.setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    list.setColour (juce::ListBox::outlineColourId, Tema::linha);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    folderButton.onClick = [this] { chooseFolder(); };
    addChildComponent (folderButton);
    addButton.onClick = [this] { addMusic(); };
    addChildComponent (addButton);
    fitButton.onClick = [this] { fitToMusic(); };
    addChildComponent (fitButton);
    extendButton.onClick = [this] { extendToTv(); };
    addChildComponent (extendButton);
    openButton.onClick = [this] { loadProject(); };
    addAndMakeVisible (openButton);
    saveButton.onClick = [this] { saveProject(); };
    addAndMakeVisible (saveButton);
    saveAsButton.setButtonText (tr (Txt::ShowMeSaveAsProject));
    saveAsButton.onClick = [this] { saveProjectAs(); };
    addAndMakeVisible (saveAsButton);

    previewLabel.setText (tr (Txt::ShowMePreview), juce::dontSendNotification);
    previewLabel.setColour (juce::Label::textColourId, Tema::nevoa);
    previewLabel.setFont (Tema::fonte (15.0f));
    addChildComponent (previewLabel);
    addChildComponent (preview);
    startButton.getProperties().set ("principal", true);
    startButton.onClick = [this] { startShow(); };
    addAndMakeVisible (startButton);
    closeButton.onClick = [this]
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>())
            w->exitModalState (0);
    };
    addAndMakeVisible (closeButton);

    // O NVDA le o titulo de cada caixa, mas quem enxerga via uma coluna de caixas sem nome
    // nenhum: cada uma ganha o seu rotulo na tela, com o mesmo texto que o NVDA fala.
    for (auto* caixa : { &pageBox, &screenBox, &timeBox, &fadeBox, &endBox, &outBox, &deckBox, &styleBox })
    {
        if (caixa == &styleBox)
            continue;       // o rotulo dela e o styleLabel (os 7 daqui tem posicao fixa)

        auto* r = rotulos.add (new juce::Label ({}, caixa->getTitle()));
        r->setColour (juce::Label::textColourId, Tema::nevoa);
        r->setFont (Tema::fonte (15.0f));
        r->setJustificationType (juce::Justification::centredRight);
        addChildComponent (r);
    }

    // Tab: pagina, controles da pagina, lista, e por fim os botoes de baixo. O que nao esta na
    // pagina do momento fica invisivel, e o Tab passa por cima.
    int ordem = 1;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &pageBox, &folderButton, &screenBox, &timeBox,
                                                                        &fadeBox, &endBox, &outBox, &namesBox, &zoomBox, &messageEditor, &styleBox, &fitButton, &extendButton,
                                                                        &addButton, &deckBox, &list,
                                                                        &openButton, &saveButton, &saveAsButton, &startButton, &closeButton })
        c->setExplicitFocusOrder (ordem++);

    // O F6 ja abre com o ultimo projeto que o DJ usou. Na preparacao de uma festa a janela e aberta
    // e fechada dezenas de vezes, e abrir o arquivo de novo a cada vez custava tempo e uma caixa de
    // arquivo inteira para atravessar com o leitor de tela. Se o arquivo sumiu, abre vazia e calada.
    if (const juce::File ultimo (Settings::lastShowMeProject()); ultimo.existsAsFile())
        fillFromProject (ultimo);

    showPage (Page::fotos, false);
}

ShowMeWindow::~ShowMeWindow() = default;

void ShowMeWindow::open (juce::Component* near, ShowMeHost* host)
{
    auto* janela = new ShowMeWindow (host);
    juce::Component::SafePointer<ShowMeWindow> safe (janela);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (janela);
    options.dialogTitle = tr (Txt::ShowMeTitle);
    options.componentToCentreAround = near;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();

    Queda::depois (300, "Show Me: foco na janela", [safe]
    {
        if (safe == nullptr)
            return;

        if (auto* w = safe->getTopLevelComponent())
            w->toFront (true);

        safe->focusFirst();
        announce (tr (Txt::ShowMeTitle) + ". " + safe->summary(), false);
    });
}

void ShowMeWindow::mostrarPagina (int pagina)
{
    pageBox.setOptions (pageBox.getItems(), juce::jlimit (0, 2, pagina));
    showPage ((Page) juce::jlimit (0, 2, pagina), false);
}

void ShowMeWindow::focusFirst()
{
    pageBox.grabKeyboardFocus();
}

juce::String ShowMeWindow::summary() const
{
    return proj.folder.isDirectory()
             ? tr (Txt::ShowMeFolderChosen, proj.folder.getFileName(), juce::String (fotos.size()))
             : tr (Txt::ShowMeFolderNone);
}

void ShowMeWindow::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ShowMeWindow::resized()
{
    auto area = getLocalBounds().reduced (Tema::gap2);
    {
        auto linha = area.removeFromTop (34);

        if (! rotulos.isEmpty())
            rotulos[0]->setBounds (linha.removeFromLeft (200).withTrimmedRight (Tema::gap1));

        pageBox.setBounds (linha);
    }
    area.removeFromTop (Tema::gap2);

    auto rodape = area.removeFromBottom (40);
    area.removeFromBottom (Tema::gap1);
    const int largura = (rodape.getWidth() - 4 * Tema::gap1) / 5;
    openButton.setBounds (rodape.removeFromLeft (largura));
    rodape.removeFromLeft (Tema::gap1);
    saveButton.setBounds (rodape.removeFromLeft (largura));
    rodape.removeFromLeft (Tema::gap1);
    saveAsButton.setBounds (rodape.removeFromLeft (largura));
    rodape.removeFromLeft (Tema::gap1);
    startButton.setBounds (rodape.removeFromLeft (largura));
    rodape.removeFromLeft (Tema::gap1);
    closeButton.setBounds (rodape);

    // Cada caixa com o seu rotulo a esquerda (o rotulo 0 e o da propria caixa de paginas).
    auto comRotulo = [this, &area] (CafSelector& caixa, int qual)
    {
        auto linha = area.removeFromTop (34);
        rotulos[qual]->setBounds (linha.removeFromLeft (200).withTrimmedRight (Tema::gap1));
        caixa.setBounds (linha);
        area.removeFromTop (Tema::gap2);
    };

    if (page == Page::fotos)
    {
        folderButton.setBounds (area.removeFromTop (36));
        area.removeFromTop (Tema::gap1);
        folderLabel.setBounds (area.removeFromTop (24));
        warningLabel.setBounds (area.removeFromBottom (24));
        area.removeFromBottom (Tema::gap1);

        // A previa fica numa coluna a direita, para quem enxerga conferir a posicao da foto antes
        // de o telao abrir. So quando ha largura sobrando: em janela estreita, a lista vem primeiro.
        const bool cabe = area.getWidth() > 620;
        previewLabel.setVisible (cabe);
        preview.setVisible (cabe);

        if (cabe)
        {
            auto coluna = area.removeFromRight (280);
            area.removeFromRight (Tema::gap2);
            previewLabel.setJustificationType (juce::Justification::centredLeft);
            previewLabel.setBounds (coluna.removeFromTop (22));
            coluna.removeFromTop (Tema::gap1);
            preview.setBounds (coluna);
        }

        list.setBounds (area);
    }
    else if (page == Page::exibicao)
    {
        comRotulo (screenBox, 1);
        comRotulo (timeBox, 2);
        comRotulo (fadeBox, 3);
        comRotulo (endBox, 4);
        comRotulo (outBox, 5);
        namesBox.setBounds (area.removeFromTop (30));
        area.removeFromTop (Tema::gap1);
        zoomBox.setBounds (area.removeFromTop (30));
        area.removeFromTop (Tema::gap1);
        // O rotulo da mensagem e comprido: fica numa linha so dele, em cima do campo, que ocupa a
        // largura toda (num rotulo de 200 pontos a letra encolhia ate ficar dificil de ler).
        messageLabel.setJustificationType (juce::Justification::centredLeft);
        messageLabel.setBounds (area.removeFromTop (22));
        messageEditor.setBounds (area.removeFromTop (34));
        area.removeFromTop (Tema::gap1);
        {
            auto linha = area.removeFromTop (34);
            styleLabel.setBounds (linha.removeFromLeft (200).withTrimmedRight (Tema::gap1));
            styleBox.setBounds (linha);
        }
        area.removeFromTop (Tema::gap2);
        fitButton.setBounds (area.removeFromTop (36));
        area.removeFromTop (Tema::gap1);
        extendButton.setBounds (area.removeFromTop (36));
    }
    else
    {
        addButton.setBounds (area.removeFromTop (36));
        area.removeFromTop (Tema::gap1);
        comRotulo (deckBox, 6);
        list.setBounds (area);
    }
}

void ShowMeWindow::showPage (Page p, bool speak)
{
    page = p;
    const bool fotosPage = p == Page::fotos;
    const bool showPg = p == Page::exibicao;
    const bool musicPg = p == Page::musica;

    folderButton.setVisible (fotosPage);
    folderLabel.setVisible (fotosPage);
    warningLabel.setVisible (fotosPage);
    previewLabel.setVisible (fotosPage);        // o resized ainda tira, se a janela for estreita
    preview.setVisible (fotosPage);

    if (! fotosPage)
        preview.clear();
    screenBox.setVisible (showPg);
    timeBox.setVisible (showPg);
    fadeBox.setVisible (showPg);
    endBox.setVisible (showPg);
    outBox.setVisible (showPg);

    if (rotulos.size() == 7)
    {
        rotulos[0]->setVisible (true);

        for (int i = 1; i <= 5; ++i)
            rotulos[i]->setVisible (showPg);

        rotulos[6]->setVisible (musicPg);
    }

    namesBox.setVisible (showPg);
    zoomBox.setVisible (showPg);
    messageLabel.setVisible (showPg);
    messageEditor.setVisible (showPg);
    styleLabel.setVisible (showPg);
    styleBox.setVisible (showPg);
    fitButton.setVisible (showPg);
    extendButton.setVisible (showPg);
    addButton.setVisible (musicPg);
    deckBox.setVisible (musicPg);
    list.setVisible (! showPg);
    // As telas sao lidas de novo ao abrir a pagina: o DJ pode ter acabado de ligar a TV no HDMI,
    // e nao faz sentido ele ter que fechar e abrir a janela para a TV aparecer na lista.
    if (showPg)
    {
        telas = ShowMe::screens();
        juce::StringArray nomes;

        for (int i = 0; i < telas.size(); ++i)
            nomes.add (ShowMe::screenText (telas, i));

        if (nomes != screenBox.getItems())
            screenBox.setOptions (nomes, juce::jmax (0, ShowMe::chooseScreen (telas, proj.screenName)));

        // Sem segunda tela as fotos iriam para a tela do proprio DJ, que nao ve o engano acontecer.
        // Com a TV ligada e o Windows duplicando, o programa sabe disso e diz o que fazer.
        if (speak && telas.size() < 2)
        {
            const auto m = ShowMe::monitorsNow();
            announce (tr (m.duplicating || m.targets > m.screens ? Txt::ShowMeDuplicating : Txt::ShowMeOneScreen), false);
        }
    }

    list.setTitle (tr (musicPg ? Txt::ShowMeMusicList : Txt::ShowMePhotoList));
    list.updateContent();
    resized();

    if (speak)
        announce (pageBox.getText() + ". " + summary(), false);
}

//==============================================================================
void ShowMeWindow::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::ShowMeFolderButton),
                                                   proj.folder.isDirectory() ? proj.folder : Settings::musicFolder());

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Show Me: pasta");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [pausa, this] (const juce::FileChooser& fc)
    {
        auto pasta = fc.getResult();

        if (! pasta.isDirectory())
            return;

        // Outra pasta de fotos e outra festa (beta2): o projeto que estava aberto deixa de ser o
        // deste trabalho, e o "Salvar" pergunta o nome em vez de gravar por cima do projeto antigo.
        // Nada da festa anterior vai junto (decisao do DJ, 27/11): o "Feliz 15 anos, Maria!" de
        // ontem nao pode aparecer no telao de hoje, nem a trilha dela. Os giros saem tambem: sao
        // guardados pelo nome do arquivo, e outra pasta pode ter um IMG_0001 que nao estava deitado.
        if (pasta != proj.folder)
        {
            projectFile = juce::File();
            proj.music.clear();
            proj.endMessage.clear();
            proj.turns.clear();
            messageEditor.setText ({}, juce::dontSendNotification);
        }

        proj.folder = pasta;
        proj.removed.clear();
        rescanFolder();
        list.grabKeyboardFocus();
    });
}

void ShowMeWindow::Leitora::run()
{
    auto lidas = ShowMe::scan (onde);

    if (threadShouldExit())
        return;

    auto* j = janela.getComponent();
    juce::MessageManager::callAsync ([janela = this->janela, lidas]
    {
        if (auto* w = janela.getComponent())
            w->folderRead (lidas);
    });
    juce::ignoreUnused (j);
}

void ShowMeWindow::rescanFolder()
{
    if (! proj.folder.isDirectory())
    {
        todas.clearQuick();
        rescan();
        return;
    }

    // Numa thread propria: a janela continua respondendo ao NVDA enquanto a pasta e lida.
    leitora = std::make_unique<Leitora> (*this, proj.folder);
    leitora->startThread (juce::Thread::Priority::low);
    folderLabel.setText (tr (Txt::ShowMeReadingFolder), juce::dontSendNotification);
    announce (tr (Txt::ShowMeReadingFolder), false);
}

void ShowMeWindow::folderRead (juce::Array<Photo> lidas)
{
    todas = std::move (lidas);
    rescan();
    announce (summary(), false);
}

void ShowMeWindow::rescan()
{
    fotos.clearQuick();

    for (auto& p : todas)
        if (! proj.removed.contains (p.file.getFileName()))
        {
            p.extraQuarters = proj.turns [p.file.getFileName()].getIntValue() & 3;
            fotos.add (p);
        }

    folderLabel.setText (summary(), juce::dontSendNotification);
    warningLabel.setText (ShowMe::sequenceWarning (fotos), juce::dontSendNotification);
    list.updateContent();
    list.repaint();
}

void ShowMeWindow::removeChosen()
{
    const int linha = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (linha, fotos.size()))
        return;

    const auto nome = fotos.getReference (linha).file.getFileName();
    proj.removed.addIfNotAlreadyThere (nome);
    rescan();
    list.selectRow (juce::jmin (linha, fotos.size() - 1));
    announce (tr (Txt::ShowMeOutOfShow, nome), false);
}

void ShowMeWindow::rotateChosen (int direction)
{
    const int linha = list.getSelectedRow();

    if (page != Page::fotos || ! juce::isPositiveAndBelow (linha, fotos.size()))
        return;

    // O arquivo nao e tocado: o giro fica guardado no projeto, pelo nome da foto. A etiqueta da
    // camera pode estar errada - e o DJ nao tem como ver isso -, entao ele conserta na mao e o
    // conserto vai junto com o projeto para a festa.
    const auto nome = fotos.getReference (linha).file.getFileName();
    const int quartos = (proj.turns [nome].getIntValue() + direction + 4) & 3;
    proj.turns.set (nome, juce::String (quartos));
    rescan();
    list.selectRow (linha);
    updatePreview();
    announce (quartos == 0 ? tr (Txt::ShowMeTurnNone, nome)
                           : tr (Txt::ShowMeTurnEm, nome, juce::String (quartos * 90)), false);
}

bool ShowMeWindow::keyPressed (const juce::KeyPress& key)
{
    // G gira a foto escolhida um quarto de volta para a direita; Shift+G, para a esquerda. So na
    // pagina das fotos, e so quando a lista esta no foco, para nao atrapalhar quem esta digitando.
    if (page == Page::fotos && list.hasKeyboardFocus (true)
        && (key.getTextCharacter() == 'g' || key.getTextCharacter() == 'G'))
    {
        rotateChosen (key.getModifiers().isShiftDown() ? -1 : 1);
        return true;
    }

    return false;
}

void ShowMeWindow::addMusic()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::ShowMeAddMusic), Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.m4a;*.aac;*.wma");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Show Me: adicionar musica");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectMultipleItems,
                          [pausa, this] (const juce::FileChooser& fc)
    {
        for (auto& f : fc.getResults())
            if (f.existsAsFile())
                proj.music.addIfNotAlreadyThere (f);

        list.updateContent();
        list.grabKeyboardFocus();
        announce (summary(), false);
    });
}

void ShowMeWindow::removeMusic()
{
    const int linha = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (linha, proj.music.size()))
        return;

    const auto nome = proj.music.getReference (linha).getFileName();
    proj.music.remove (linha);
    list.updateContent();
    list.selectRow (juce::jmin (linha, proj.music.size() - 1));
    announce (tr (Txt::ShowMeMusicOut, nome), false);
}

void ShowMeWindow::applyFromControls()
{
    const int tela = screenBox.getSelectedIndex();
    proj.screenName = juce::isPositiveAndBelow (tela, telas.size()) ? telas.getReference (tela).name : juce::String();
    proj.secondsPerPhoto = temposNaCaixa[juce::jlimit (0, temposNaCaixa.size() - 1, timeBox.getSelectedIndex())];
    proj.transitionSeconds = temposDaTransicao[juce::jmax (0, fadeBox.getSelectedIndex())];
    proj.deck = juce::jmax (0, deckBox.getSelectedIndex());
    proj.speakNames = namesBox.getToggleState();
    proj.slowZoom = zoomBox.getToggleState();
    proj.endMessage = messageEditor.getText().trim();
    proj.cardStyle = juce::jmax (0, styleBox.getSelectedIndex());
    proj.atEnd = juce::jmax (0, endBox.getSelectedIndex());
    const int qualSaida = outBox.getSelectedIndex();
    proj.fadeOutSeconds = qualSaida <= 0 ? 0.0 : temposDeSaida[juce::jmin (qualSaida - 1, temposDeSaida.size() - 1)];
}

void ShowMeWindow::saveProject()
{
    // Como no editor de texto: se o projeto ja tem nome, guarda por cima e pronto. Perguntar o nome
    // a cada correcao de uma foto virava um estorvo - e, para quem usa leitor de tela, uma caixa de
    // arquivo inteira para atravessar.
    if (projectFile.getFullPathName().isNotEmpty())
    {
        applyFromControls();
        Settings::setLastShowMeProject (projectFile.getFullPathName());
        announce (tr (proj.save (projectFile) ? Txt::ShowMeSaved : Txt::ShowMeSaveFailed), false);
        return;
    }

    saveProjectAs();
}

void ShowMeWindow::saveProjectAs()
{
    // O nome sugerido: o do projeto aberto; num projeto novo, o nome da pasta das fotos
    // ("Aniversario Maria.showme"), que e como o DJ acha a festa depois.
    auto sugerido = projectFile.getFullPathName().isNotEmpty() ? projectFile
                  : pastaDosProjetos().getChildFile (proj.folder.isDirectory()
                                                         ? juce::File::createLegalFileName (proj.folder.getFileName()) + ".showme"
                                                         : juce::String ("festa.showme"));

    chooser = std::make_unique<juce::FileChooser> (tr (Txt::ShowMeSaveProject), sugerido, "*.showme");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Show Me: salvar projeto");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [pausa, this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();

        if (f == juce::File())
            return;

        if (! f.hasFileExtension ("showme"))
            f = f.withFileExtension ("showme");

        applyFromControls();
        projectFile = f;
        Settings::setLastShowMeProject (f.getFullPathName());
        announce (tr (proj.save (f) ? Txt::ShowMeSaved : Txt::ShowMeSaveFailed), false);
    });
}

void ShowMeWindow::loadProject()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::ShowMeOpenProject), pastaDosProjetos(), "*.showme");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Show Me: abrir projeto");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode, [pausa, this] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();

        if (! f.existsAsFile())
            return;

        fillFromProject (f);
    });
}

void ShowMeWindow::fillFromProject (const juce::File& f)
{
    if (! f.existsAsFile())
        return;

    projectFile = f;
    proj = ShowMe::Project::load (f);
    Settings::setLastShowMeProject (f.getFullPathName());

    const juce::StringArray nomesDasTelas (screenBox.getItems()), decks (deckBox.getItems()),
                             fins (endBox.getItems()), saidas (outBox.getItems());
    screenBox.setOptions (nomesDasTelas, juce::jmax (0, ShowMe::chooseScreen (telas, proj.screenName)));
    temposNaCaixa = temposPorFoto;
    timeBox.setOptions (segundosTexto (temposNaCaixa), maisPerto (temposNaCaixa, proj.secondsPerPhoto));
    fadeBox.setOptions (segundosTexto (temposDaTransicao), maisPerto (temposDaTransicao, proj.transitionSeconds));
    deckBox.setOptions (decks, proj.deck);
    endBox.setOptions (fins, proj.atEnd);
    outBox.setOptions (saidas, maisPerto (temposDeSaida, proj.fadeOutSeconds) + (proj.fadeOutSeconds > 0.0 ? 1 : 0));
    namesBox.setToggleState (proj.speakNames, juce::dontSendNotification);
    zoomBox.setToggleState (proj.slowZoom, juce::dontSendNotification);
    messageEditor.setText (proj.endMessage, juce::dontSendNotification);
    styleBox.setOptions (juce::StringArray (styleBox.getItems()), proj.cardStyle);
    rescanFolder();
}

void ShowMeWindow::fitToMusic()
{
    applyFromControls();

    if (fotos.isEmpty())
    {
        announce (tr (proj.folder.isDirectory() ? Txt::ShowMeReadingFolder : Txt::ShowMeNoPhotos), false);
        return;
    }

    const double trilha = ShowMe::musicSeconds (proj.music);

    if (trilha <= 0.0)
    {
        announce (tr (Txt::ShowMeFitNoMusic), false);
        return;
    }

    const auto conta = ShowMe::fitToMusic (fotos.size(), trilha, proj.transitionSeconds);
    proj.secondsPerPhoto = conta.perPhoto;
    proj.transitionSeconds = conta.transition;

    // O valor calculado entra na caixa como uma opcao a mais, para o DJ ouvir onde esta e poder
    // sair dele com as setas se quiser.
    temposNaCaixa = temposPorFoto;
    temposNaCaixa.addIfNotAlreadyThere (conta.perPhoto);
    std::sort (temposNaCaixa.begin(), temposNaCaixa.end());
    timeBox.setOptions (segundosTexto (temposNaCaixa), maisPerto (temposNaCaixa, conta.perPhoto));
    fadeBox.setOptions (segundosTexto (temposDaTransicao), maisPerto (temposDaTransicao, conta.transition));

    juce::String fala = tr (Txt::ShowMeFitResult, juce::String (fotos.size()), durationForSpeech (trilha),
                            numeroFalado (conta.perPhoto));

    if (proj.music.size() > 1)
        fala << " " << tr (Txt::ShowMeFitManyMusics, juce::String (proj.music.size()));

    if (conta.transition < temposDaTransicao[maisPerto (temposDaTransicao, proj.transitionSeconds)] + 0.001
        && conta.transition != proj.transitionSeconds)
        fala << " " << tr (Txt::ShowMeFitFade, numeroFalado (conta.transition));

    if (conta.tooFast)
        fala << " " << tr (Txt::ShowMeFitFast, juce::String (conta.photosForFive),
                           durationForSpeech (conta.musicForFive), juce::String (fotos.size()));

    announce (fala, false);
}

void ShowMeWindow::extendToTv()
{
    const auto antes = ShowMe::monitorsNow();

    if (antes.targets < 2)
    {
        announce (tr (Txt::ShowMeExtendNothing), false);
        return;
    }

    if (! ShowMe::extendDisplays())
    {
        announce (tr (Txt::ShowMeExtendFailed), false);
        return;
    }

    showPage (Page::exibicao, false);       // le as telas de novo e refaz a lista
    announce (tr (Txt::ShowMeExtendDone, juce::String (telas.size())), false);
}

void ShowMeWindow::startShow()
{
    applyFromControls();

    if (fotos.isEmpty())
    {
        // A pasta pode estar sendo lida ainda: a exibicao espera a lista, nao comeca vazia.
        announce (tr (proj.folder.isDirectory() ? Txt::ShowMeReadingFolder : Txt::ShowMeNoPhotos), false);
        return;
    }

    // So uma tela, mas tem TV ligada: o Windows esta duplicando. Aqui a intencao do DJ nao tem
    // ambiguidade nenhuma - ele mandou comecar a exibicao, e as fotos tem que ir para a TV -,
    // entao o proprio programa estende, em vez de mandar ele fazer isso na mao e sem ver.
    if (telas.size() < 2 && ShowMe::monitorsNow().targets >= 2 && ShowMe::extendDisplays())
    {
        telas = ShowMe::screens();
        announce (tr (Txt::ShowMeExtendDone, juce::String (telas.size())), false);
    }

    // A janela de preparo fecha PRIMEIRO, e o telao abre logo depois, ja sem nada modal na tela.
    // Assim nada fica modal: com as fotos no ar o DJ tem o CAF-DJ inteiro de volta, e o Alt+Tab
    // leva e traz entre o telao e a mesa. E na beta1, com o telao aberto antes de a janela de
    // preparo sair, a janelinha da placa de video (zoom) nascia "fora da janela modal": o Windows
    // apitava e o telao ficava preto.
    // Copia o que a exibicao precisa: esta janela e apagada quando o dialogo fecha.
    auto oProjeto = proj;
    auto asFotos = fotos;
    auto* host = dono;

    if (auto* w = findParentComponentOfClass<juce::DialogWindow>())
        w->exitModalState (0);

    juce::MessageManager::callAsync ([oProjeto, asFotos, host]
    {
        const int quantasTelas = ShowMe::screens().size();

        auto exibicao = std::make_unique<ShowMeScreen> (oProjeto, asFotos, host);
        exibicao->begin();

        // O Alt+Tab do Windows so lista janela normal. Com windowIsTemporary, que era o que esta
        // exibicao usava, ela ficava fora do Alt+Tab e da barra de tarefas: o DJ nao tinha como voltar
        // para a mesa a nao ser fechando o Show Me. Agora ela aparece no Alt+Tab, com nome proprio.
        exibicao->setName (tr (Txt::ShowMeTitle));
        exibicao->addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);

        // Com a TV ligada e a tela estendida, a exibicao fica sempre por cima: ela esta na TV, nao
        // atrapalha a mesa. Com uma tela so, ficar sempre por cima prendia o DJ - o Alt+Tab trazia o
        // CAF-DJ e a exibicao continuava na frente dele. Ali ela se comporta como janela normal.
        exibicao->setAlwaysOnTop (quantasTelas >= 2);
        exibicao->setVisible (true);
        exibicao->toFront (true);
        exibicao->grabKeyboardFocus();

        // So agora, com o telao na tela e nada modal, a placa de video entra (zoom lento).
        exibicao->startVideo();

        if (host != nullptr)
            host->showMeStarted (std::move (exibicao));
    });
}

//==============================================================================
int ShowMeWindow::getNumRows()
{
    return page == Page::musica ? proj.music.size() : fotos.size();
}

juce::String ShowMeWindow::getNameForRow (int row)
{
    if (page == Page::musica)
        return juce::isPositiveAndBelow (row, proj.music.size()) ? proj.music.getReference (row).getFileName() : juce::String();

    return ShowMe::rowText (fotos, row);
}

void ShowMeWindow::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto texto = getNameForRow (row);

    if (texto.isEmpty())
        return;

    if (selected)
        g.fillAll (Tema::selecao);

    g.setColour (Tema::gelo);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText (texto, 8, 0, width - 16, height, juce::Justification::centredLeft, true);
}

void ShowMeWindow::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    list.selectRow (row);
    announce (getNameForRow (row), false);
}

void ShowMeWindow::deleteKeyPressed (int)
{
    if (page == Page::musica)
        removeMusic();
    else
        removeChosen();
}

ShowMeWindow::PhotoPreview::PhotoPreview() : juce::Thread ("Show Me previa")
{
    setAccessible (false);      // e ajuda visual: o NVDA ja le a linha da lista
    startThread (juce::Thread::Priority::low);
}

ShowMeWindow::PhotoPreview::~PhotoPreview()
{
    signalThreadShouldExit();
    notify();
    stopThread (2000);
}

void ShowMeWindow::PhotoPreview::show (const Photo& p)
{
    if (p.file == mostrando && p.extraQuarters == mostrandoQuartos && imagem.isValid())
        return;                 // ja esta na tela

    mostrando = p.file;
    mostrandoQuartos = p.extraQuarters;
    imagem = {};
    abrindo = true;
    repaint();

    {
        const juce::ScopedLock sl (trava);
        pedida = p;
        areaPedida = getLocalBounds().reduced (2);
        temPedido = true;
    }

    notify();
}

void ShowMeWindow::PhotoPreview::clear()
{
    mostrando = juce::File();
    mostrandoQuartos = -1;
    imagem = {};
    abrindo = false;
    repaint();
}

void ShowMeWindow::PhotoPreview::resized()
{
    if (mostrando != juce::File())
    {
        auto p = Photo();
        {
            const juce::ScopedLock sl (trava);
            p = pedida;
        }

        imagem = {};            // o tamanho mudou: pede de novo, no tamanho novo
        mostrando = juce::File();
        show (p);
    }
}

void ShowMeWindow::PhotoPreview::run()
{
    while (! threadShouldExit())
    {
        Photo p;
        juce::Rectangle<int> area;
        bool tem = false;

        {
            const juce::ScopedLock sl (trava);
            tem = temPedido;
            p = pedida;
            area = areaPedida;
            temPedido = false;
        }

        if (! tem || area.getWidth() < 8 || area.getHeight() < 8)
        {
            wait (-1);
            continue;
        }

        auto img = ShowMe::PhotoLoader::prepare (p, area);

        if (threadShouldExit())
            return;

        juce::Component::SafePointer<PhotoPreview> seguro (this);
        const auto arquivo = p.file;
        const int quartos = p.extraQuarters;

        juce::MessageManager::callAsync ([seguro, img, arquivo, quartos]
        {
            if (seguro == nullptr || seguro->mostrando != arquivo || seguro->mostrandoQuartos != quartos)
                return;         // enquanto abria, o DJ escolheu outra: esta nao serve mais

            seguro->imagem = img;
            seguro->abrindo = false;
            seguro->repaint();
        });
    }
}

void ShowMeWindow::PhotoPreview::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (juce::Colours::black);
    g.fillRect (r);
    g.setColour (Tema::linha);
    g.drawRect (r, 1);

    if (imagem.isValid())
    {
        g.drawImageAt (imagem, r.getX() + (r.getWidth() - imagem.getWidth()) / 2,
                               r.getY() + (r.getHeight() - imagem.getHeight()) / 2);
        return;
    }

    g.setColour (Tema::nevoa);
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (tr (abrindo ? Txt::ShowMePreviewOpening : Txt::ShowMePreviewNone),
                      r.reduced (8), juce::Justification::centred, 3);
}

void ShowMeWindow::updatePreview()
{
    const int linha = list.getSelectedRow();

    if (page == Page::fotos && juce::isPositiveAndBelow (linha, fotos.size()))
        preview.show (fotos.getReference (linha));
    else
        preview.clear();
}

void ShowMeWindow::selectedRowsChanged (int row)
{
    updatePreview();

    if (row >= 0)
        announce (getNameForRow (row), false);
}
}
