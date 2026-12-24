#include "Tema.h"
#include "NvdaInfo.h"
#include "Watchdog.h"
#include "Version.h"
#include "AudioFormats.h"
#include "MainComponent.h"
#include "EditorTags.h"
#include "Interface.h"
#include "KeyModes.h"
#include "Lang.h"
#include "SlowLog.h"
#include "Speech.h"
#include "Dialogs.h"
#include "Platform.h"
#include "Abertura.h"
#include "SmartFader.h"
#include "Settings.h"
#include "Suporte.h"
#include "AutoCafPanel.h"
#include "AudioMemory.h"
#include "Queda.h"

namespace cafdj
{
namespace
{
    /** Ha algum valor invalido (NaN ou infinito) no bloco? */
    bool hasInvalid (const juce::AudioBuffer<float>& b, int channels, int n)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* d = b.getReadPointer (ch);

            for (int i = 0; i < n; ++i)
                if (! std::isfinite (d[i]))
                    return true;
        }

        return false;
    }

    // Volume: no modo Volume (F11), Ctrl+1 e Ctrl+2 (Deck A), Ctrl+9 e Ctrl+0 (Deck B).
    // Avanco e tempo: nos modos Avanco e BPM (F11), Ctrl (Deck A) ou Alt (Deck B) + V/A e B/A.
    const DeckKeys keysA { "Q", "W", "Ctrl+L", "modo BPM, Ctrl+A e Ctrl+B" };
    const DeckKeys keysB { "P", "O", "Alt+L", "modo BPM, Alt+A e Alt+B" };

    constexpr double seekStep    = 5.0;   // segundos
    constexpr double bpmStep     = 0.1;   // BPM por toque no modo BPM (nao porcento: ver nudgeTempoBpm)
    constexpr double volumeStep  = 5.0;   // porcento
    constexpr double xfaderStep  = 0.1;

    /** Pergunta "Sim" ou "Nao". O foco comeca no "Nao", para um Enter sem querer nao parar o baile.
        Esc e Alt+F4 nesta janela tambem contam como "Nao". */
    class ConfirmPanel : public juce::Component
    {
    public:
        ConfirmPanel (const juce::String& question, std::function<void (bool)> answerCallback)
            : callback (std::move (answerCallback))
        {
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);

            message.setText (question, juce::dontSendNotification);
            message.setFont (juce::FontOptions (20.0f, juce::Font::bold));
            message.setJustificationType (juce::Justification::centred);
            message.setColour (juce::Label::textColourId, Tema::gelo);
            addAndMakeVisible (message);

            yesButton.setButtonText (tr (Txt::Yes));
            noButton.setButtonText (tr (Txt::No));
            yesButton.onClick = [this] { answer (true); };
            noButton.onClick  = [this] { answer (false); };

            for (auto* b : { &yesButton, &noButton })
            {
                b->setColour (juce::TextButton::buttonColourId, Tema::botao);
                b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
                addAndMakeVisible (b);
            }

            yesButton.setExplicitFocusOrder (1);
            noButton.setExplicitFocusOrder (2);
            setSize (460, 170);
        }

        ~ConfirmPanel() override
        {
            if (! answered && callback)
                callback (false);
        }

        void focusFirst()                   { noButton.grabKeyboardFocus(); }
        void paint (juce::Graphics& g) override { g.fillAll (Tema::palco); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16);
            auto buttons = r.removeFromBottom (48);
            message.setBounds (r);
            yesButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (8, 0));
            noButton.setBounds (buttons.reduced (8, 0));
        }

    private:
        void answer (bool yes)
        {
            answered = true;
            auto cb = callback;
            closeParentDialog (*this);   // apaga este painel

            if (cb)
                cb (yes);
        }

        juce::Label message;
        CafButton yesButton, noButton;
        std::function<void (bool)> callback;
        bool answered = false;
    };

    /** Janela de dialogo que sabe quando o DJ desistiu: Esc e Alt+F4 passam pelo closeButtonPressed;
        o Aplicar e os fechamentos do proprio programa saem pelo exitModalState e nao passam aqui. */
    class JanelaDialogo : public juce::DialogWindow
    {
    public:
        JanelaDialogo (const juce::String& title, std::function<void()> aoDesistirIn)
            : juce::DialogWindow (title, juce::LookAndFeel::getDefaultLookAndFeel()
                                             .findColour (juce::ResizableWindow::backgroundColourId), true, true),
              aoDesistir (std::move (aoDesistirIn))
        {}

        void closeButtonPressed() override
        {
            if (aoDesistir)
                aoDesistir();

            setVisible (false);
        }

        /** O Esc do JUCE so escondia a janela, sem passar pelo closeButtonPressed: o Config fechava sem
            desfazer (teste do DJ de 13/12, 0.81-beta1). */
        bool escapeKeyPressed() override
        {
            closeButtonPressed();
            return true;
        }

    private:
        std::function<void()> aoDesistir;
    };

    /** Abre uma janela, avisa pelo NVDA e coloca o foco dentro dela. aoDesistir: Esc ou Alt+F4. */
    template <typename ContentType>
    void openDialog (ContentType* content, const juce::String& title, juce::Component* parent,
                     std::function<void()> aoDesistir = {})
    {
        juce::Component::SafePointer<ContentType> safe (content);

        auto* janela = new JanelaDialogo (title, std::move (aoDesistir));
        janela->setUsingNativeTitleBar (true);
        janela->setContentOwned (content, true);
        janela->centreAroundComponent (parent, janela->getWidth(), janela->getHeight());
        janela->setResizable (true, false);
        janela->setVisible (true);
        janela->enterModalState (true, nullptr, true);

        Queda::depois (300, "Janela modal: foco e titulo", [safe, title]
        {
            if (safe == nullptr)
                return;

            if (auto* window = safe->getTopLevelComponent())
                window->toFront (true);

            safe->focusFirst();
            announce (title, false);
        });
    }
}

MainComponent::MainComponent()
    : deckA ("A", engineA, keysA, Palette::deckA()),
      deckB ("B", engineB, keysB, Palette::deckB()),
      mixerPanel (engineA, engineB, meter)
{
    Abertura::marca ("outras partes do programa");   // os grupos grandes tem marca propria (beta7)

    // Biblioteca, "Combina com o que esta tocando" (0.82): o deck no ar. Com os dois tocando, o que sai mais
    // alto no Master (volume vezes crossfader), como no "Carregar se o deck nao estiver no ar".
    library.deckNoAr = [this] (double& bpm, juce::String& tom, int& semitons)
    {
        auto noAr = [] (const DeckEngine& e) { return e.isPlaying() ? e.channelVolume() * e.crossfaderGain() : -1.0f; };
        const float a = noAr (engineA), b = noAr (engineB);

        if (a < 0.0f && b < 0.0f)
            return false;

        const auto& e = a >= b ? engineA : engineB;
        bpm = e.currentBpm();
        tom = e.getKey();
        semitons = e.keySemitones();
        return true;
    };

    // O Gerar Logs leva o retrato de agora, sem zerar as contagens (beta7).
    Suporte::retratoAntesDosLogs() = [this] { audioDiagnosis (false, true); };
    registerAudioFormats (formatManager);
    readAheadThread.startThread (juce::Thread::Priority::high);


    setTitle ("CAF-DJ");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus (true);

    // Parar um deck pela janela principal (Play, Cue ou backspin) desliga o Auto-CAF:
    // o DJ assumiu os decks.
    for (auto* d : { &deckA, &deckB })
        d->onUserStop = [this]
        {
            if (autoCaf.isRunning())
            {
                autoCaf.stop (false);
                announce (tr (Txt::AutoCafOff), false);
            }
        };

    // "Carregou Faixa, Liga Cue do Fone e Desliga do Outro" (Config, Controladora): a pre-escuta
    // passa para o deck que o DJ acabou de carregar. Calado: o DJ ja escolheu a opcao. O Auto-CAF
    // carrega por outro caminho e nao mexe no fone.
    deckA.onDjLoaded = [this] { if (Settings::loadSetsPhonesCue()) { engineA.setHeadphoneCue (true);  engineB.setHeadphoneCue (false); } oferecerStems (0); };
    deckB.onDjLoaded = [this] { if (Settings::loadSetsPhonesCue()) { engineB.setHeadphoneCue (true);  engineA.setHeadphoneCue (false); } oferecerStems (1); };

    deckA.volumeTextProvider = [this] { return mixerPanel.volumeText (0); };
    deckB.volumeTextProvider = [this] { return mixerPanel.volumeText (1); };
    mixerPanel.onCrossfaderMoved = [this] (double t) { smartFaderFollow (t); };

    addAndMakeVisible (deckA);
    addAndMakeVisible (mixerPanel);
    addAndMakeVisible (deckB);

    // Cada deck sabe do outro, para a opcao "igualar ao deck que esta tocando" do Config.
    deckA.setOtherDeck (&engineB);
    deckB.setOtherDeck (&engineA);
    deckA.setOtherPanel (&deckB);
    deckB.setOtherPanel (&deckA);

    helpButton.setButtonText (tr (Txt::HelpButton));
    helpButton.setHelpText (tr (Txt::HelpButtonHint));
    helpButton.onClick = [this] { showHelp(); };
    addAndMakeVisible (helpButton);

    // Audio (F2) e Auto-CAF (F4) ficam dentro do Config.
    configButton.setButtonText (tr (Txt::ConfigButton));
    configButton.setHelpText (tr (Txt::ConfigButtonHint));
    configButton.onClick = [this] { showConfig(); };
    addAndMakeVisible (configButton);

    for (auto* b : { &helpButton, &configButton })
    {
        b->spaceActivates = false;     // a barra de espaco e o tap
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
    }

    // Biblioteca dentro da janela (antes era a janela do F5): o Tab chega nela entre a Ajuda e o
    // Config, e o BROWSE da controladora mexe nesta mesma lista.
    libraryPanel = std::make_unique<LibraryPanel> (library, [this] (int d, const juce::File& f)
    {
        (d == 0 ? deckA : deckB).loadInBackground (f);
    }, nullptr, true);
    addAndMakeVisible (*libraryPanel);

    // Fase 2 da tela (0.75): pads do sampler para o mouse, por cima da linha de cima da Biblioteca.
    samplerNaTela = std::make_unique<SamplerNaTela> (sampler);
    addAndMakeVisible (*samplerNaTela);
    libraryPanel->onLayout = [this] { posicionaSamplerNaTela(); };

    // As pastas sao lidas em segundo plano desde ja (beta8); a lista da ultima vez aparece na hora.
    library.comecaLeitura();

    // As pastas sao lidas logo depois de abrir, sem atrasar a abertura.
    Queda::depois (2000, "Abertura: ler as pastas da Biblioteca", [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr && safe->libraryPanel != nullptr)
            safe->libraryPanel->activate();
    });

    // --- Tela para o mouse (fase 1, beta2) ---
    // As duas ondas com zoom ficam no alto, uma em cima da outra: quem enxerga ve se as batidas
    // estao juntas. Continuam sendo dos decks (eles redesenham); so o lugar na tela mudou.
    addAndMakeVisible (deckA.gradeDoAlto());
    addAndMakeVisible (deckB.gradeDoAlto());

    // Sync pelo mouse: o mesmo da tecla S do modo Sync.
    deckA.onSyncClicked = [this] { KeyModes::Command c; c.kind = KeyModes::Command::syncDeck; c.deck = 0; handleModeCommand (c); };
    deckB.onSyncClicked = [this] { KeyModes::Command c; c.kind = KeyModes::Command::syncDeck; c.deck = 1; handleModeCommand (c); };

    // EQ, filtro, master e fone do mixer pelo mouse: os mesmos caminhos dos knobs da controladora,
    // calados (quem usa o mouse esta vendo o botao girar).
    mixerPanel.onEq = [this] (int d, int band, double v) { (d == 0 ? deckA : deckB).setEqFromController ((DeckEffects::Band) band, v); };
    mixerPanel.onFilter = [this] (int d, double v) { (d == 0 ? deckA : deckB).setFilterFromController (v); };
    mixerPanel.onMaster = [this] (double knob) { masterVolume.store ((float) (knob * knob)); };
    mixerPanel.onPhones = [this] (double knob) { phonesVolume.store ((float) (knob * knob)); };
    mixerPanel.masterAgora = [this] { return std::sqrt ((double) masterVolume.load()); };
    mixerPanel.phonesAgora = [this] { return std::sqrt ((double) phonesVolume.load()); };

    // Fase 3 e 4 da tela (0.75-beta5): Trim, fone de cada deck, Mix do fone e microfone, pelos mesmos
    // caminhos da controladora e do teclado. Os botoes falam (como as teclas); os botoes giratorios
    // ficam calados (quem usa o mouse esta vendo).
    mixerPanel.onTrim = [this] (int d, double v) { (d == 0 ? deckA : deckB).setTrimFromController (v); };
    mixerPanel.trimAgora = [this] (int d) { return (double) (d == 0 ? engineA : engineB).getTrimKnob(); };
    mixerPanel.onCue = [this] (int d) { announce ((d == 0 ? deckA : deckB).toggleHeadphoneCue (hasPhonesOutput())); };
    mixerPanel.cueAgora = [this] (int d) { return (d == 0 ? engineA : engineB).isHeadphoneCue(); };
    mixerPanel.onHeadMix = [this] (double v) { headMix.store ((float) v); };
    mixerPanel.headMixAgora = [this] { return (double) headMix.load(); };
    mixerPanel.onMic = [this]
    {
        KeyModes::Command c;
        c.kind = KeyModes::Command::micMute;
        micCommand (c);
    };
    mixerPanel.micEstado = [this] { return micInputs.load() <= 0 ? 0 : mic.isMuted() ? 2 : 1; };
    mixerPanel.onMicVolume = [this] (int db) { mic.nudgeVolume ((db - mic.volumeDb()) / 3); };
    mixerPanel.micVolumeAgora = [this] { return mic.volumeDb(); };

    showMeButton.setButtonText ("Show Me");
    showMeButton.onClick = [this] { showShowMe(); };
    recordButton.setButtonText (tr (Txt::MouseRecord));
    recordButton.setToggleable (true);
    recordButton.onClick = [this]
    {
        if (recorder.getState() == Recorder::State::idle)
            recordStart();
        else
            recordStop();

        atualizaBarraDeCima();
    };

    // Fase 4 da tela (0.75-beta5): Auto-CAF (o mesmo do Ctrl+F4) e Smart Fader (Ctrl+F), juntos,
    // um pouco separados dos outros botoes da barra.
    autoCafButton.setButtonText (tr (Txt::MouseAutoCafPlay));
    autoCafButton.setTitle (tr (Txt::AutoCafTitle));
    autoCafButton.setToggleable (true);
    autoCafButton.onClick = [this]
    {
        keyPressed (juce::KeyPress (juce::KeyPress::F4Key, juce::ModifierKeys::ctrlModifier, 0));
        atualizaBarraDeCima();
    };
    smartFaderButton.setButtonText ("Smart Fader");
    smartFaderButton.setToggleable (true);
    smartFaderButton.onClick = [this] { toggleSmartFader(); atualizaBarraDeCima(); };

    for (auto* b : { &showMeButton, &recordButton, &autoCafButton, &smartFaderButton })
    {
        TelaMouse::soMouse (*b);
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
        addAndMakeVisible (*b);
    }

    // Gravando: vermelho (0.75-beta5, Be My AI), como a luz REC de um gravador.
    recordButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb3261e));
    recordButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);

    // O metronomo pelo botao da tela precisa saber se ha saida de fone.
    deckA.temSaidaDeFone = [this] { return hasPhonesOutput(); };
    deckB.temSaidaDeFone = [this] { return hasPhonesOutput(); };

    tituloDaTela.setText ("CAF-DJ", juce::dontSendNotification);
    tituloDaTela.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    tituloDaTela.setAccessible (false);     // a barra de titulo do Windows ja diz o nome
    addAndMakeVisible (tituloDaTela);

    // Ordem do Tab: Deck A, Mixer, Deck B, Ajuda, Biblioteca, Configuracoes.
    deckA.setExplicitFocusOrder (1);
    mixerPanel.setExplicitFocusOrder (2);
    deckB.setExplicitFocusOrder (3);
    helpButton.setExplicitFocusOrder (4);
    libraryPanel->setExplicitFocusOrder (5);
    configButton.setExplicitFocusOrder (6);

    Loudness::setEnabled (Settings::autoGain());
    Loudness::setMasterLevelDb (Settings::masterLevelDb());
    lastMasterLevel = Loudness::masterLevelGain();

    // Separa uma vez da outra no registro de eventos do Shift+F2 (beta3).
    Abertura::marca ("telas");
    SlowLog::noteEvent ("CAF-DJ " + appVersion() + " aberto. " + retratoDoComputador());
    Abertura::marca ("retrato do computador (placa de video e discos)");

    // Stems, etapa 0 (beta4): o Config pede o teste por aqui.
    Stems::ligacao().testar = [this] (int deck) { testarStems (deck); };
    Stems::ligacao().rodando = [this] { return stems.rodando(); };
    stems.aoTerminar = [this] (const Stems::Resultado& r) { stemsTerminou (r); };

    // Etapa 1: a fila dos stems.
    filaStems.avisar = [] (const juce::String& fala, const juce::String& evento)
    {
        SlowLog::noteEvent (evento);
        announce (fala, false);     // sem cortar o que o NVDA estiver falando
    };
    filaStems.testeRodando = [this] { return stems.rodando(); };
    filaStems.mudou = [this] { library.stemsChanged(); atualizaStemsDosDecks(); guardaFilaStems(); };
    Stems::lerDoConfig();
    Stems::ligacao().pedir = [this] (const juce::File& f) { return filaStems.pedir (f); };

    // Analisar na Biblioteca (0.77): nao analisa com musica tocando (decisao do DJ, 09/12).
    analiseBiblioteca.algumDeckTocando = [this] { return engineA.isPlaying() || engineB.isPlaying(); };
    AnaliseLigacao::ligacao().faixa = [this] (const juce::File& f) { return analiseBiblioteca.analisarFaixa (f); };
    AnaliseLigacao::ligacao().pasta = [this] (const juce::File& d) { return analiseBiblioteca.analisarPasta (d); };
    ConfigPanel::abrirManual = [this] { showHelp(); };

    // Esc no Config desfez opcoes (0.80-beta4): religa o que depende delas, como as caixas fazem.
    ConfigPanel::aoDesfazer = [this] (const juce::StringArray& chaves)
    {
        auto mudou = [&chaves] (const juce::String& inicio)
        {
            for (auto& c : chaves)
                if (c.startsWith (inicio))
                    return true;

            return false;
        };

        Loudness::setMasterLevelDb (Settings::masterLevelDb());
        Loudness::setEnabled (Settings::autoGain());
        NvdaVoice::setKnobDropPercent (Settings::nvdaVoiceKnobDrop());
        Stems::lerDoConfig();
        mixerPanel.reapplyCrossfaderCurve();

        if (mudou ("interfaceSize"))
            Interface::apply (Settings::interfaceSize());

        if (mudou ("stemsKeepQueue"))
            if (auto& guardar = Stems::ligacao().guardarFila)
                guardar();

        if (mudou ("micEnabled"))
            AudioMemory::applyMic (deviceManager);

        if (mudou ("sampler"))
        {
            sampler.releaseFiles();
            sampler.reload();
            sampler.refreshOptions();
        }

        if (mudou ("modeloControladora") && controller != nullptr)
        {
            controller->reloadUserMaps();
            controller->reconnectOthers();
        }
    };
    escFecha.anotaTecla = [] (const juce::String& t) { SlowLog::noteKey (t); };

    // Editor de tags (0.80): faixa tocando, na fila dos stems ou em analise fica de fora; deck parado recarrega.
    EditorTags::ligacao().ocupada = [this] (const juce::File& f) -> juce::String
    {
        if ((engineA.getFile() == f && engineA.isPlaying()) || (engineB.getFile() == f && engineB.isPlaying()))
            return tr (Txt::TagsTocando);

        if (auto& estado = Stems::ligacao().estado)
            if (estado (f).isNotEmpty())
                return tr (Txt::TagsNaFilaStems);

        if (analiseBiblioteca.usa (f))
            return tr (Txt::TagsEmAnalise);

        return {};
    };
    EditorTags::ligacao().gravou = [this] (const juce::File& f)
    {
        juce::String s;

        if (deckA.temRecarga (f) && deckA.recarregar())  s << ", " << tr (Txt::TagsDeckAtualizado, "A");
        if (deckB.temRecarga (f) && deckB.recarregar())  s << ", " << tr (Txt::TagsDeckAtualizado, "B");

        return s;
    };
    EditorTags::ligacao().soltar = [this] (const juce::File& f)
    {
        deckA.soltarParaGravar (f);
        deckB.soltarParaGravar (f);
    };
    EditorTags::ligacao().recarregar = [this] (const juce::File& f)
    {
        if (deckA.temRecarga (f))  deckA.recarregar();
        if (deckB.temRecarga (f))  deckB.recarregar();
    };
    EditorTags::ligacao().gridPronto = [this] (const juce::File& f, const TrackBeats& b)
    {
        auto troca = [&] (DeckEngine& e, DeckPanel& d)
        {
            const auto agora = e.getBeats();

            // So troca o grid provisorio (ancora 0, o BPM do editor); se o DJ mexeu, fica o dele.
            if (e.getFile() == f && agora.bpm == b.bpm && agora.anchor == 0.0)
            {
                e.setBeats (b);
                d.refresh();
            }
        };
        troca (engineA, deckA);
        troca (engineB, deckB);
    };
    Stems::ligacao().estado = [this] (const juce::File& f) { return filaStems.estado (f); };
    Stems::ligacao().esperando = [this] { return filaStems.esperando(); };
    Stems::ligacao().apagar = [this] (const juce::File& f) { return apagaStems (f); };
    Stems::ligacao().guardarFila = [this] { guardaFilaStems(); };
    Stems::ligacao().tirarDaFila = [this] (const juce::File& f)
    {
        return filaStems.tirar (f) ? tr (Txt::StemsApagadaDaFila, f.getFileNameWithoutExtension()) : juce::String();
    };

    // Fila dos stems guardada (beta8): so com a caixa marcada na Guia Stems. Sem fala (decisao do DJ).
    if (Settings::stemsKeepQueue())
    {
        juce::StringArray guardada;
        guardada.addLines (Stems::Guardados::arquivoDaFila().loadFileAsString());
        int quantas = 0;

        for (auto& caminho : guardada)
            if (caminho.isNotEmpty() && juce::File::isAbsolutePath (caminho) && juce::File (caminho).existsAsFile())
            {
                filaStems.pedir (juce::File (caminho));
                ++quantas;
            }

        if (quantas > 0)
            SlowLog::noteEvent ("fila dos stems continuada: " + juce::String (quantas) + " faixas");
    }

    // O desenho pelo processador ja escolhido em outra vez vale desde o comeco (beta3).
    if (Settings::drawWithCpu())
        juce::MessageManager::callAsync ([] { desenharPeloProcessador(); });

    // 1280 por 690 (beta2): no notebook de 1366 por 768 do DJ a janela cabe inteira com a barra de
    // titulo e a barra de tarefas. A tela foi desenhada para caber tambem em 1180 por 680.
    setSize (1280, 690);

    // Sons do sampler (pasta Samples dentro da pasta das musicas).
    // Os sons que vem com o CAF-DJ vao para Samples\CAF-DJ (cada um uma vez); os do DJ ficam em Samples\User.
    // 0.81-beta4 (decisao do DJ, 16/12): lidos numa thread, depois que a janela aparece. No notebook do DJ,
    // com HD, a primeira abertura do dia gastava 2,2 s aqui com a janela ainda fechada (o Tab nao fazia nada).
    {
        const auto pastaSamples = sampler.folder();
        const auto musicas = Settings::musicFolder().getChildFile ("Samples");
        const auto doCafDj = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                 .getParentDirectory().getChildFile ("Samples CAF-DJ");
        const double inicio = juce::Time::getMillisecondCounterHiRes();

        sampler.reloadEmSegundoPlano ([pastaSamples, musicas, doCafDj]
                                      {
                                          Sampler::adoptOld (musicas, pastaSamples);
                                          Sampler::installBundled (doCafDj, pastaSamples);
                                      },
                                      [inicio] (int quantos)
                                      {
                                          SlowLog::noteEvent ("sons do sampler lidos depois da janela: " + juce::String (quantos)
                                                              + " em " + juce::String ((juce::Time::getMillisecondCounterHiRes() - inicio) / 1000.0, 1) + " s");
                                      });
    }
    Abertura::marca ("fila dos stems e sons do sampler");
    sampler.secondsToNextBeat = [this] { return secondsToNextBeat(); };

    // Abre o audio com a configuracao salva da ultima vez (se houver).
    auto saved = juce::XmlDocument::parse (settingsFile());
    // Ate 8 saidas: o master e os fones vao para os pares escolhidos na tela Audio
    // (padrao: master nos canais 1 e 2, fones nos canais 3 e 4, quando a placa tem).
    // Cronometro mais fino (0.78-beta4): na abertura com o notebook do DJ recem-ligado, "abrir o audio"
    // levou 3,3 de 4,9 s. Separa a procura das placas (cada tipo de driver do Windows) da abertura da placa.
    {
        juce::StringArray tipos;

        for (auto* tipo : deviceManager.getAvailableDeviceTypes())
            tipos.add (tipo->getTypeName() + " " + juce::String (tipo->getDeviceNames (false).size()));

        Abertura::marca ("procurar as placas (" + tipos.joinIntoString (", ") + ")");
    }

    setAudioChannels (0, 8, saved.get());
    Abertura::marca ("abrir a placa de som");

    // A ultima placa configurada volta sozinha, mesmo que o Windows tenha mudado o numero
    // dela ("Linha (2- DDJ-FLX4)" virou "Linha (3- DDJ-FLX4)"), com o master e os fones dela.
    AudioMemory::restorePreferred (deviceManager);
    AudioMemory::applyRouting (deviceManager);

    // O microfone sempre comeca desligado: liga so quando o DJ marca a caixa (evita microfonia
    // ao abrir, por exemplo sem a controladora, com o microfone do notebook).
    Settings::setMicEnabled (false);
    AudioMemory::applyMic (deviceManager);
    deviceManager.addChangeListener (this);
    Abertura::marca ("escolher a placa de som");

    // As unidades de disco do Config (secao Biblioteca) ja vao sendo consultadas, fora da janela.
    ConfigPanel::prepareDrives();

    // Logo depois do boot a placa USB pode ainda estar acordando: confere de novo daqui a pouco.
    Queda::depois (4000, "Abertura: conferir a placa de som de novo", [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->checkPreferredCard();
    });

    startTimerHz (16);
    juce::Desktop::getInstance().addFocusChangeListener (this);
    // Opcao do Config, secao Avancado: o loopMIDI aberto impede algumas controladoras de mandar comandos.
    if (Settings::stopLoopMidi() && platform::stopLoopMidi() > 0)
        juce::Thread::sleep (500);     // o Windows leva um instante para soltar as portas

    Abertura::marca ("unidades de disco e loopMIDI");
    setupController();
    Abertura::marca ("controladoras (portas MIDI)");

    Queda::depois (600, "Abertura: ativar a janela e o foco", [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->activateWindowAndFocus (true);
    });
}

void MainComponent::activateWindowAndFocus (bool firstTime)
{
    // Ativa a janela de verdade (como sair e voltar com Alt+Tab) e poe o foco no botao Deck A.
    if (auto* window = getTopLevelComponent())
    {
        window->toFront (true);

        if (auto* peer = window->getPeer())
            platform::forceForeground (peer->getNativeHandle());
    }

    deckA.focusFirstControl();

    if (! firstTime)
        return;

    // Confere de novo um pouco depois; se o foco ainda nao chegou, tenta outra vez.
    Queda::depois (500, "Foco: conferir de novo", [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr)
            return;

        if (! safe->hasKeyboardFocus (true) || ! juce::Process::isForegroundProcess())
            safe->activateWindowAndFocus (false);

        // A lista de atalhos no Bloco de Notas (atalhos.txt) acompanha sempre a versao.
        HelpViewer::writeShortcutsFile (helpText());

        // Depois que o NVDA falou o botao em foco, a saudacao.
        Queda::depois (700, "Abertura: saudacao", [safe]
        {
            if (safe == nullptr)
                return;

            juce::String welcome = tr (Txt::Welcome);

            // "Versao de teste 13" (o numero do teste, para o voluntario saber qual tem instalada).
            if (isTestBuild())
            {
                const auto label = appVersion();
                const auto number = label.fromLastOccurrenceOf ("teste", false, true).trim();
                welcome << tr (Txt::TestBuildNote, number.isNotEmpty() ? number : label);
            }

            // Controladora ja ligada ao abrir: o aviso vem junto com a saudacao.
            if (safe->controller != nullptr && safe->controller->connectedName().isNotEmpty())
                welcome << tr (Txt::WelcomeController, safe->controller->connectedName());

            if (! isNvdaConnected())
                welcome << tr (Txt::WelcomeNoNvda);

            // Placa com saida de fone, mas master e fones no mesmo par: o fone fica mudo.
            if (auto* device = safe->deviceManager.getCurrentAudioDevice())
                if (device->getActiveOutputChannels().countNumberOfSetBits() >= 4
                    && Settings::masterPair() == Settings::phonesPair())
                    welcome << tr (Txt::WelcomePhonesSamePair);

            announce (welcome, false);

            // Depois da saudacao, a pergunta da coleta de dados (so na primeira abertura).
            Queda::depois (5000, "Abertura: pergunta da coleta de dados", [safe]
            {
                if (safe != nullptr)
                    safe->perguntaColetaDeDados();
            });
        });
    });
}

MainComponent::~MainComponent()
{
    Suporte::retratoAntesDosLogs() = nullptr;

    // "Coletar Dados para Suporte": o ultimo retrato, ao fechar (aqui mesmo, sem segundo plano).
    if (tocouDesdeRetrato && Settings::supportData())
        audioDiagnosis (false, true, false);

    EscritaFundo::esperar (3000);       // os registros que ainda estao na fila do disco
    Stems::ligacao() = {};
    ConfigPanel::abrirManual = nullptr;
    ConfigPanel::aoDesfazer = nullptr;
    if (libraryPanel != nullptr)
        libraryPanel->onLayout = nullptr;
    samplerNaTela.reset();
    stems.aoTerminar = nullptr;
    filaStems.avisar = nullptr;
    filaStems.mudou = nullptr;
    nvdaVoice.setEnabled (false);      // o NVDA volta a falar no computador antes de tudo fechar
    juce::Desktop::getInstance().removeFocusChangeListener (this);

    if (keyRescueWindow != nullptr)
        keyRescueWindow->removeKeyListener (&keyRescue);

    // Pedidos: esvazia ao fechar, se o DJ escolheu assim (Config, secao Biblioteca).
    if (Settings::clearRequestsOnClose())
        Settings::setLibraryRequests ({});
    deviceManager.removeChangeListener (this);
    controller.reset();
    platform::restartLoopMidi();       // o loopMIDI volta ao sair (as portas do rekordbox, por exemplo)
    stopTimer();
    shutdownAudio();
    readAheadThread.stopThread (2000);
}

void MainComponent::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    engineA.output().prepareToPlay (samplesPerBlockExpected, sampleRate);
    engineB.output().prepareToPlay (samplesPerBlockExpected, sampleRate);

    for (auto& b : deckBuffers)
        b.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));

    masterBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    clickBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    samplerBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    recordBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    sampler.prepareToPlay (samplesPerBlockExpected, sampleRate);
    nvdaVoice.prepare (sampleRate);
    NvdaVoice::setKnobDropPercent (Settings::nvdaVoiceKnobDrop());
    micIn.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    mic.prepare (sampleRate, samplesPerBlockExpected);

    if (auto* device = deviceManager.getCurrentAudioDevice())
        micInputs.store (juce::jmin (2, device->getActiveInputChannels().countNumberOfSetBits()));
    else
        micInputs.store (0);

    lastGain[0] = engineA.getMasterGain();
    lastGain[1] = engineB.getMasterGain();
    lastTrim[0] = engineA.getChannelGain();
    lastTrim[1] = engineB.getChannelGain();
    deviceRate = sampleRate;
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill)
{
    const double startMs = juce::Time::getMillisecondCounterHiRes();
    const double budget = deviceRate > 0.0 ? bufferToFill.numSamples * 1000.0 / deviceRate : 0.0;

    // A placa pediu o bloco bem depois do esperado? (sinal de que algo travou o audio)
    if (lastCallbackMs > 0.0 && budget > 0.0 && startMs - lastCallbackMs > budget * 2.5 + 5.0)
        lateCallbacks.fetch_add (1);

    lastCallbackMs = startMs;

    // Play no tempo certo (Sync): o deck que espera a batida sai no comeco do bloco certo.
    if (budget > 0.0)
    {
        engineA.audioBlockStarting (budget / 1000.0);
        engineB.audioBlockStarting (budget / 1000.0);
    }

    renderAudio (bufferToFill);

    // Onde a agulha dos dois decks esta no fim deste bloco, anotado junto (a trava do Sync compara
    // estas anotacoes, e nao leituras da janela feitas no meio de um bloco).
    if (deviceRate > 0.0)
        playheadClockMs += bufferToFill.numSamples * 1000.0 / deviceRate;

    ++playheadBlock;
    engineA.notePlayhead (playheadBlock, playheadClockMs);
    engineB.notePlayhead (playheadBlock, playheadClockMs);

    const double tookMs = juce::Time::getMillisecondCounterHiRes() - startMs;
    blockBudgetMs.store (budget);
    totalBlocks.fetch_add (1);

    if (tookMs > worstBlockMs.load())
    {
        worstBlockMs.store (tookMs);
        worstBlockAt.store (juce::Time::currentTimeMillis());
    }

    if (tookMs >= 200.0 && tookMs > audioStallMs.load())
        audioStallMs.store (tookMs);        // o timer da janela anota no lentidao.txt

    if (budget > 0.0 && tookMs > budget * 0.8)
        slowBlocks.fetch_add (1);
}

void MainComponent::renderClicks (int d, double pos0, double pos1, int n)
{
    auto& e = d == 0 ? engineA : engineB;
    auto& c = clicks[d];
    const double rate = deviceRate > 0.0 ? deviceRate : 44100.0;

    // Uma batida nova dentro deste bloco?
    if (e.isMetronomeOn() && e.isPlaying() && pos1 > pos0 && pos1 - pos0 < 1.0)
    {
        const auto b = e.getBeats();
        const double period = b.period();

        if (period > 0.0)
        {
            const double k = std::ceil ((pos0 - b.anchor) / period);
            const double beatTime = b.anchor + k * period;

            if (beatTime >= pos0 && beatTime < pos1)
            {
                const int offset = juce::jlimit (0, n - 1, (int) ((beatTime - pos0) / (pos1 - pos0) * n));
                const auto beatNumber = (juce::int64) k;
                const bool downbeat = ((beatNumber % 4) + 4) % 4 == 0;

                c.length = (int) (0.025 * rate);
                c.remaining = c.length;
                c.phase = 0.0;
                c.freq = downbeat ? 1600.0 : 1000.0;

                // Comeca do ponto exato da batida dentro do bloco.
                for (int i = offset; i < n && c.remaining > 0; ++i)
                {
                    const float env = (float) c.remaining / (float) c.length;
                    const float v = 0.45f * env * env * (float) std::sin (c.phase);
                    clickBuffer.addSample (0, i, v);
                    clickBuffer.addSample (1, i, v);
                    c.phase += juce::MathConstants<double>::twoPi * c.freq / rate;
                    --c.remaining;
                }

                return;
            }
        }
    }

    // Termina um "tic" que comecou no bloco anterior.
    for (int i = 0; i < n && c.remaining > 0; ++i)
    {
        const float env = (float) c.remaining / (float) juce::jmax (1, c.length);
        const float v = 0.45f * env * env * (float) std::sin (c.phase);
        clickBuffer.addSample (0, i, v);
        clickBuffer.addSample (1, i, v);
        c.phase += juce::MathConstants<double>::twoPi * c.freq / rate;
        --c.remaining;
    }
}

juce::String MainComponent::jogAndHotCueReport()
{
    juce::String s;
    const auto jog = SlowLog::jogText();

    if (jog.isNotEmpty())
        s << T ("  Jog e Sync: ") << jog << ".";

    if (! SlowLog::recentHotCues().isEmpty())
        s << T ("  Hot cues: ") << SlowLog::recentHotCues().joinIntoString (", ") << ".";

    // Cada faixa carregada, com o que aconteceu com o Sync (alpha4).
    if (! SlowLog::recentLoads().isEmpty())
        s << T ("  Faixas carregadas: ") << SlowLog::recentLoads().joinIntoString ("; ") << ".";

    // Placa de som, controladoras e Show Me, inclusive em vezes anteriores (beta3).
    if (const auto eventos = SlowLog::recentEvents(); ! eventos.isEmpty())
        s << T ("  Eventos: ") << eventos.joinIntoString ("; ") << ".";

    // As ultimas opcoes do Config que mudaram, inclusive em vezes anteriores (beta3).
    if (const auto mudancas = SlowLog::recentConfigChanges(); ! mudancas.isEmpty())
        s << T ("  Mudanças no Config: ") << mudancas.joinIntoString ("; ") << ".";

    s << recordingReport();

    // Cada deck: o ultimo pulo (hot cue, Cue) esperou o disco? Saiu no ponto?
    DeckEngine* engines[2] = { &engineA, &engineB };

    for (int d = 0; d < 2; ++d)
    {
        auto& e = *engines[d];

        if (! e.isLoaded() || e.lastSeekWaitMs() < 0.0)
            continue;

        s << T ("  Último pulo do deck ") << (d == 0 ? "A" : "B") << T (": esperou o disco ")
          << SlowLog::decimal (e.lastSeekWaitMs(), 1) << " ms"
          << (e.lastSeekGaveUp() ? T (" e desistiu (saiu depois do ponto)") : T (", saiu no ponto"))
          << T ("; pulos que esperaram o disco: ") << e.seeksWaited() << T (", que desistiram: ") << e.seeksGaveUp() << ".";
    }

    return s;
}

juce::String MainComponent::recordingContext() const
{
    // Para o lentidao.txt: a gravacao em WAV escreve no disco o tempo todo e pode disputar a cabeca
    // do HD com a leitura das musicas (26/11: o DJ gravava com o proprio CAF-DJ em 25/11 a noite).
    return recorder.getState() == Recorder::State::recording ? juce::String ("; gravando em WAV") : juce::String();
}

juce::String MainComponent::recordingReport()
{
    // A gravacao, no Shift+F2 (alpha4): ligada ou nao, ha quanto tempo, em que disco, e se o disco
    // deixou de receber algum pedaco. Musica e gravacao no mesmo HD disputam a mesma cabeca de leitura.
    juce::String s (T ("  Gravação: "));
    const auto rs = recorder.getState();

    if (rs == Recorder::State::idle)
        return s + T ("desligada.");

    if (rs == Recorder::State::waiting)
        s << T ("esperando o Play");
    else
        s << T ("gravando em WAV há ") << SlowLog::decimal (recorder.seconds() / 60.0, 1) << " min";

    const auto destino = recorder.currentFile().getFullPathName();
    s << T (", em ") << destino;

    // O mesmo HD fisico, e nao so a mesma letra: o DJ grava no D: e as musicas ficam em outra
    // particao do mesmo HD (26/11). Pela letra, o diagnostico diria "outro disco", e seria mentira.
    auto letra = [] (const juce::String& path) { return path.substring (0, 2).toUpperCase(); };
    auto fisico = [] (const juce::String& path) { return platform::physicalDiskOf (path.toWideCharPointer()); };
    const int discoGravacao = fisico (destino);
    juce::StringArray mesmo;
    bool outraParticao = false;

    for (int d = 0; d < 2; ++d)
    {
        const auto& e = d == 0 ? engineA : engineB;

        if (! e.isLoaded())
            continue;

        const auto musica = e.getFile().getFullPathName();
        const bool mesmaLetra = letra (musica) == letra (destino);
        const int discoMusica = fisico (musica);
        const bool mesmoHd = mesmaLetra || (discoGravacao >= 0 && discoMusica == discoGravacao);

        if (mesmoHd)
        {
            mesmo.add (d == 0 ? "A" : "B");
            outraParticao = outraParticao || ! mesmaLetra;
        }
    }

    if (! mesmo.isEmpty())
        s << T (" (mesmo HD da música do deck ") << mesmo.joinIntoString (T (" e do "))
          << (outraParticao ? T (", em outra partição") : juce::String()) << ")";

    s << T ("; pedaços que o disco não recebeu a tempo: ") << recorder.droppedBlocks() << ".";
    return s;
}

juce::String MainComponent::audioDiagnosis (bool reset, bool automatico, bool emSegundoPlano)
{
    auto ms = [] (double v) { return tr (Txt::DiagMs, juce::String (v, 1).replaceCharacter ('.', ',')); };

    juce::String s = tr (Txt::DiagTitle);

    if (totalBlocks.load() == 0)
        s << tr (Txt::DiagNotRunning);
    else
        s << tr (Txt::DiagBlocks, ms (blockBudgetMs.load()), ms (worstBlockMs.load()), slowBlocks.load(),
                 lateCallbacks.load(), limiterBlocks.load(), invalidFixes.load());

    if (totalBlocks.load() > 0 && phonesLimiterBlocks.load() > 0)
        s << tr (Txt::DiagPhonesLimiter, phonesLimiterBlocks.load());

    // Um bloco que passou muito do tempo: a que horas, para cruzar com o lentidao.txt.
    if (totalBlocks.load() > 0 && worstBlockAt.load() > 0 && worstBlockMs.load() > juce::jmax (20.0, blockBudgetMs.load() * 2.0))
        s << tr (Txt::DiagWorstAt, juce::Time (worstBlockAt.load()).formatted ("%H:%M:%S"));

    // O disco nao entregou a musica a tempo (o deck falhou um instante, o resto seguiu).
    if (ReadAheadSource::diskMisses() > 0)
        s << tr (Txt::DiagDiskMisses, ReadAheadSource::diskMisses());

    // Cada deck, etapa por etapa: onde o som some?
    DeckEngine* engines[2] = { &engineA, &engineB };
    auto pct = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };

    for (int d = 0; d < 2; ++d)
    {
        auto& e = *engines[d];
        if (! e.isLoaded())
        {
            s << tr (Txt::DiagDeckEmpty, d == 0 ? "A" : "B");
            continue;
        }

        s << tr (e.isPlaying() ? Txt::DiagDeckPlaying : Txt::DiagDeckStopped, d == 0 ? "A" : "B",
                 pct (deckPeak[d].load()), pct (deckTrimmedPeak[d].load()), pct (e.getMasterGain()), pct (deckOutPeak[d].load()));

        juce::StringArray fx;

        for (int i = 0; i < DeckEffects::numEffects; ++i)
            if (e.getEffects().isOn ((DeckEffects::Effect) i))
                fx.add (DeckEffects::nameOf ((DeckEffects::Effect) i));

        if (! fx.isEmpty())
            s << tr (Txt::DiagEffects, fx.joinIntoString (", "));

        if (e.getLoop().isActive())
            s << tr (Txt::DiagLoopOn);

        s << ".";

        // O grid: BPM com as casas, de onde veio (analise ou ajuste do DJ) e o tempo do fader.
        if (e.getBeats().known())
            s << tr (Txt::DiagGrid, juce::String (e.getBeats().bpm, 2),
                     tr (e.getBeats().fromTap ? Txt::DiagGridByYou : Txt::DiagGridAnalysis),
                     juce::String ((d == 0 ? deckA : deckB).tempoPercent(), 2));

        // Key Lock: muda como o Play sai (com ele, o som passa pelo SoundTouch). 0.74-alpha2.
        s << tr (e.keyLock() ? Txt::DiagKeyLockOn : Txt::DiagKeyLockOff);

        s << peakCause (d);
    }

    // A que distancia estao as batidas (o Sync acertou?) e se a trava esta segurando. A trava aparece
    // mesmo com um deck parado: assim o diagnostico diz se houve Sync, e nao so se as batidas batem.
    auto lock = deckA.isSyncLocked() ? tr (Txt::DiagLockedA)
              : (deckB.isSyncLocked() ? tr (Txt::DiagLockedB) : tr (Txt::DiagNoLock));

    // O DJ pode ter ajustado a fase no jog: nesse caso as batidas nao ficam em cima umas das outras
    // de proposito, e o que interessa saber e se a trava esta guardando o ajuste dele.
    // O numero das batidas e sempre "o B em relacao ao A". O ajuste guardado pela trava e do ponto de
    // vista do deck travado, entao, quando quem esta travado e o A, ele vem com o sinal trocado em
    // relacao ao primeiro numero. Contado assim, o diagnostico dizia "batidas a 31,1 ms, ajuste de
    // -27,1 ms": parecia um erro de 58 ms quando o erro de verdade era de 4. Aqui os dois numeros
    // passam a falar a mesma lingua, e a diferenca entre eles e o quanto a trava esta errando.
    const double wanted = deckA.isSyncLocked() ? -deckA.syncLockOffset() : deckB.syncLockOffset();

    if (std::abs (wanted) > 0.003)
        lock << tr (Txt::DiagLockOffset, juce::String (wanted * 1000.0, 1));

    if (engineA.isPlaying() && engineB.isPlaying() && engineA.getBeats().known() && engineB.getBeats().known())
        s << tr (Txt::DiagBeatsApart, juce::String (deckB.beatPhaseOffset (engineA) * 1000.0, 1), lock);
    else if (engineA.isLoaded() && engineB.isLoaded())
        s << " " << lock.trimCharactersAtStart (", ") << ".";

    s << tr (Txt::DiagCardChoice, AudioMemory::lastDecision());

    // Knobs MASTER e fone da controladora (Numark, Hercules): a FLX4 controla os dela na propria placa.
    {
        const int mv = juce::roundToInt (std::sqrt (masterVolume.load()) * 100.0f);
        const int pv = juce::roundToInt (std::sqrt (phonesVolume.load()) * 100.0f);

        if (mv < 100 || pv < 100)
            s << tr (Txt::DiagKnobs, mv, pv);
    }

    // Mapeamentos do usuario mudam o que a controladora faz: sempre bom saber.
    if (controller != nullptr && controller->userMappingCount() > 0)
        s << tr (Txt::DiagUserMappings, controller->userMappingCount());

    // O NVDA abaixando o som dos outros programas enquanto fala: parece o CAF-DJ falhando no baile.
    s << NvdaInfo::warning (NvdaInfo::read());

    // A tela ficou parada (travou) em algum momento?
    if (SlowLog::last().isNotEmpty())
        s << tr (Txt::DiagScreenFrozen, SlowLog::last());

    // Guarda tambem num arquivo, para mandar junto com o relato.
    // Automatico (0.75): marcado, para o suporte saber que nao foi o DJ que apertou o Shift+F2.
    const auto linha = juce::Time::getCurrentTime().toString (true, true) + "  CAF-DJ " + appVersion() + "  "
                    + (automatico ? T ("(retrato automático)  ") : juce::String()) + s + "  "
                    + AudioSettingsPanel::describe (deviceManager) + "  "
                    + (controller != nullptr ? controller->midiReport() : juce::String())
                    + (SlowLog::recentControls().isEmpty() ? juce::String()
                                                            : T ("  Últimos comandos da controladora: ") + SlowLog::recentControls().joinIntoString (", ") + ".")
                    + (SlowLog::recentMidi().empty() ? juce::String()
                                                     : T ("  Mensagens da controladora como chegaram: ") + SlowLog::midiText() + ".")
                    + jogAndHotCueReport()
                    + (controller != nullptr && controller->userMappingCount() > 0
                           ? T ("  Mapeamentos seus: ") + controller->userMappingNames().joinIntoString (", ") + "." : juce::String())
                    + (Queda::ultimasAdiadas().isEmpty() ? juce::String()
                                                         : T ("  Últimas ações adiadas: ") + Queda::ultimasAdiadas() + ".")
                    + T ("  Últimas teclas recebidas: ") + SlowLog::recentKeys().joinIntoString (", ") + ".\r\n";

    // O disco sempre fora da janela (0.80-beta3: o Shift+F2 do DJ travou 3,3 s gravando o diagnostico.txt).
    // Ao fechar (sem segundo plano), espera a fila terminar.
    EscritaFundo::depois ([linha, automatico] { Suporte::gravaDiagnostico (linha, automatico); });

    if (! emSegundoPlano)
        EscritaFundo::esperar (5000);

    if (reset)
    {
        worstBlockMs.store (0.0);
        worstBlockAt.store (0);
        slowBlocks.store (0);
        lateCallbacks.store (0);
        totalBlocks.store (0);
        limiterBlocks.store (0);
        phonesLimiterBlocks.store (0);
        invalidFixes.store (0);
        ReadAheadSource::resetDiskMisses();

        for (int d = 0; d < 2; ++d)
        {
            deckPeak[d].store (0.0f);
            deckTrimmedPeak[d].store (0.0f);
            deckOutPeak[d].store (0.0f);
            peakMoment[d].atMs.store (0);
        }
    }

    return s;
}

void MainComponent::retratoParaSuporte()
{
    // "Coletar Dados para Suporte" (0.75): a cada 10 minutos, mas so se tocou musica nesse tempo
    // (o arquivo nao cresce com o programa parado). Nao fala nada e nao zera as contagens.
    if (engineA.isPlaying() || engineB.isPlaying())
        tocouDesdeRetrato = true;

    const auto agora = juce::Time::getMillisecondCounterHiRes();

    if (ultimoRetratoMs == 0.0)
        ultimoRetratoMs = agora;

    if (agora - ultimoRetratoMs < 10.0 * 60.0 * 1000.0)
        return;

    ultimoRetratoMs = agora;

    if (tocouDesdeRetrato && Settings::supportData())
        audioDiagnosis (false, true);

    tocouDesdeRetrato = false;
}

void MainComponent::perguntaColetaDeDados()
{
    // Primeira abertura (0.75, decisao do DJ): a caixa comeca desmarcada e a pergunta vem uma vez so.
    // O foco comeca no "Nao". Fechar a janela tambem conta como "Nao".
    if (Settings::supportAsked() || Settings::usingTestFolder())
        return;

    openDialog (new ConfirmPanel (tr (Txt::ColetarDadosPergunta), [] (bool sim)
                {
                    Settings::setSupportAsked (true);
                    Settings::setSupportData (sim);
                    announce (tr (sim ? Txt::ColetarDadosLigado : Txt::ColetarDadosDesligado));
                }),
                tr (Txt::ColetarDadosTitulo), this);
}

void MainComponent::renderAudio (const juce::AudioSourceChannelInfo& bufferToFill)
{
    auto& out = *bufferToFill.buffer;
    const int start = bufferToFill.startSample;
    const int n = bufferToFill.numSamples;
    const int outChannels = out.getNumChannels();
    outputChannels.store (outChannels);

    // O microfone chega nos primeiros canais do buffer: guarda antes de virar saida.
    const int numMic = juce::jmin (micInputs.load(), out.getNumChannels(), micIn.getNumChannels());

    if (numMic > 0 && n <= micIn.getNumSamples())
        for (int ch = 0; ch < numMic; ++ch)
            micIn.copyFrom (ch, 0, out, ch, start, n);

    out.clear (start, n);

    DeckEngine* engines[2] = { &engineA, &engineB };

    // Cada deck toca no seu proprio buffer (ja com EQ e efeitos)...
    for (int d = 0; d < 2; ++d)
    {
        auto& buf = deckBuffers[d];

        if (buf.getNumSamples() < n)
            buf.setSize (2, n, false, false, true);

        buf.clear (0, n);
        juce::AudioSourceChannelInfo info (&buf, 0, n);
        const double pos0 = engines[d]->getPosition();
        engines[d]->output().getNextAudioBlock (info);

        // Metronomo: as batidas do grid que cairam dentro deste bloco.
        if (d == 0)
        {
            if (clickBuffer.getNumSamples() < n)
                clickBuffer.setSize (2, n, false, false, true);

            clickBuffer.clear (0, n);
        }

        renderClicks (d, pos0, engines[d]->getPosition(), n);

        // Diagnostico: o som que sai da faixa (ja com EQ e efeitos)...
        {
            const float blockPeak = buf.getMagnitude (0, n);

            if (blockPeak > deckPeak[d].load())
            {
                deckPeak[d].store (blockPeak);

                // ...e o que estava ligado nesse instante (so quando o pico e novo: quase nunca).
                if (blockPeak > 1.5f)
                {
                    auto& pm = peakMoment[d];
                    auto& fx = engines[d]->getEffects();
                    int mask = 0;

                    for (int i = 0; i < DeckEffects::numEffects; ++i)
                        if (fx.isOn ((DeckEffects::Effect) i))
                            mask |= 1 << i;

                    pm.atMs.store (juce::Time::currentTimeMillis());
                    pm.effects.store (mask);

                    for (int b = 0; b < 3; ++b)
                        pm.eqDb[b].store (fx.getEqDb ((DeckEffects::Band) b));

                    pm.filter.store (fx.getFilterSweep());
                    pm.backspin.store (fx.isBackspinning());
                    pm.scrubbing.store (engines[d]->isScrubbing());
                    pm.looping.store (engines[d]->getLoop().isRepeating());
                    pm.extra.store ((engines[d]->isBraking() ? 1 : 0) | (fx.tailActive() ? 2 : 0)
                                    | (engines[d]->isPlaying() ? 0 : 4));
                }
            }
        }

        // Protecao: se aparecer um valor invalido, o deck nao fica mudo para sempre.
        if (hasInvalid (buf, 2, n))
        {
            buf.clear (0, n);
            engines[d]->getEffects().resetState();
            invalidFixes.fetch_add (1);
        }

        // Trim (ganho do canal): antes do volume, vale para as caixas e para o fone.
        const float trim = engines[d]->getChannelGain();     // Trim e ganho automatico da faixa
        buf.applyGainRamp (0, n, lastTrim[d], trim);
        lastTrim[d] = trim;

        // ...depois do Trim, e o que vai para as caixas (com volume e crossfader).
        const float trimmed = buf.getMagnitude (0, n);
        deckTrimmedPeak[d].store (juce::jmax (deckTrimmedPeak[d].load(), trimmed));
        deckOutPeak[d].store (juce::jmax (deckOutPeak[d].load(), trimmed * engines[d]->getMasterGain()));
    }

    // ...o master recebe cada deck com volume e crossfader, sem estalos, mais o sampler...
    if (masterBuffer.getNumSamples() < n)
        masterBuffer.setSize (2, n, false, false, true);

    masterBuffer.clear (0, n);

    for (int d = 0; d < 2; ++d)
    {
        const float target = engines[d]->getMasterGain();

        for (int ch = 0; ch < 2; ++ch)
            masterBuffer.addFromWithRamp (ch, 0, deckBuffers[d].getReadPointer (ch), n, lastGain[d], target);

        lastGain[d] = target;
    }

    // Sampler: no master (e no fone, pelo knob de mixagem) ou so no fone (Alt+9 no modo Sampler).
    const bool samplerToPhones = samplerPhonesOnly.load() && hasPhonesOutput();

    if (samplerToPhones)
    {
        if (samplerBuffer.getNumSamples() < n)
            samplerBuffer.setSize (2, n, false, false, true);

        samplerBuffer.clear (0, n);
        sampler.mixInto (samplerBuffer, 0, n, 2, deviceRate);
    }
    else
        sampler.mixInto (masterBuffer, 0, n, 2, deviceRate);

    if (hasInvalid (masterBuffer, 2, n))
    {
        masterBuffer.clear (0, n);
        invalidFixes.fetch_add (1);
    }

    // Nivel do master (Config, secao Efeitos): folga para o volume fisico da controladora. Padrao -3 dB.
    {
        const float level = Loudness::masterLevelGain();
        masterBuffer.applyGainRamp (0, n, lastMasterLevel, level);
        lastMasterLevel = level;
    }

    // Microfone da controladora: entra no master (e na gravacao), antes do volume master e do limitador.
    if (numMic > 0 && n <= micIn.getNumSamples())
        mic.process (micIn.getArrayOfReadPointers(), numMic, masterBuffer.getWritePointer (0), masterBuffer.getWritePointer (1), n);

    // Gravacao: o som do master ANTES do knob master (o knob e so para as caixas), com um limitador
    // proprio. Assim o arquivo sai sempre no mesmo nivel, em qualquer controladora e com o knob baixo.
    if (recorder.getState() != Recorder::State::idle)
    {
        if (recordBuffer.getNumSamples() < n)
            recordBuffer.setSize (2, n, false, false, true);

        for (int ch = 0; ch < 2; ++ch)
            recordBuffer.copyFrom (ch, 0, masterBuffer, ch, 0, n);

        applyLimiter (recordBuffer, n, recordLimiterGain, lastRecordLimiterGain);
        recorder.process (recordBuffer, n, engineA.isPlaying() || engineB.isPlaying());
    }

    // Volume master (knob da controladora; a FLX4 controla o dela direto na placa).
    // Vem antes do limitador: com o master baixo, o limitador nem precisa agir (som sem distorcer).
    const float mv = masterVolume.load();
    masterBuffer.applyGainRamp (0, n, lastMasterVolume, mv);
    lastMasterVolume = mv;

    // Master em mono (Config, secao Audio): os dois lados recebem a media (nada se perde
    // quando a pista so tem um canal ligado, ou as caixas ficam longe uma da outra).
    if (Settings::masterMonoNow() && masterBuffer.getNumChannels() >= 2)
    {
        auto* l = masterBuffer.getWritePointer (0);
        auto* r = masterBuffer.getWritePointer (1);

        for (int i = 0; i < n; ++i)
            l[i] = r[i] = 0.5f * (l[i] + r[i]);
    }

    // Limitador: dois decks somados (e efeitos) podem passar do maximo da placa e estourar.
    if (applyLimiter (masterBuffer, n, limiterGain, lastLimiterGain))
        limiterBlocks.fetch_add (1);

    // Par de saidas escolhido na tela Audio (Master e Fones). Se a placa nao tiver
    // o par do master, ele volta para os canais 1 e 2.
    int m = Settings::masterPairNow() * 2;
    const int h = Settings::phonesPairNow() * 2;

    if (m + 1 >= outChannels)
        m = 0;

    for (int ch = 0; ch < juce::jmin (2, outChannels - m); ++ch)
        out.copyFrom (m + ch, start, masterBuffer, ch, 0, n);

    // ...e os fones recebem a pre-escuta, antes do volume, misturada com o master
    // pelo knob de mixagem do fone.
    if (h != m && h + 1 < outChannels)
    {
        const float mix = (headMix.load() + 1.0f) * 0.5f;   // 0 = so pre-escuta, 1 = so caixas

        for (int ch = 0; ch < 2; ++ch)
        {
            out.copyFromWithRamp (h + ch, start, masterBuffer.getReadPointer (ch), n, mix, mix);

            for (int d = 0; d < 2; ++d)
                if (engines[d]->isHeadphoneCue())
                    out.addFrom (h + ch, start, deckBuffers[d], ch, 0, n, 1.0f - mix);

            if (samplerToPhones)
                out.addFrom (h + ch, start, samplerBuffer, ch, 0, n);
        }

        const float pv = phonesVolume.load();
        out.applyGainRamp (h, start, n, lastPhonesVolume, pv);
        out.applyGainRamp (h + 1, start, n, lastPhonesVolume, pv);
        lastPhonesVolume = pv;

        // O metronomo segue o knob de fone (0.75-beta4): antes ficava fora do volume, como a voz.
        for (int ch = 0; ch < 2; ++ch)
            out.addFrom (h + ch, start, clickBuffer, ch, 0, n, pv);

        // Limitador do fone, igual ao das caixas. Antes o fone so cortava no maximo (o clip la embaixo),
        // e um deck alto na pre-escuta deformava: o Phaser no maximo deu 159% depois do Trim
        // (diagnostico de 23/11), e o DJ ouviu o som "um pouquinho deformado" no fone. Fica antes da voz
        // do NVDA, para a fala nao abaixar a musica nem ser abaixada por ela.
        {
            float* phones[2] = { out.getWritePointer (h, start), out.getWritePointer (h + 1, start) };
            juce::AudioBuffer<float> view (phones, 2, n);

            if (applyLimiter (view, n, phonesLimiterGain, lastPhonesLimiterGain))
                phonesLimiterBlocks.fetch_add (1);
        }

        // A voz do NVDA (se o complemento estiver mandando): so no fone. Segue o knob de fone das mesas MIDI
        // (relato dos voluntarios da Numark, 06/12: o knob nao abaixava a voz; na FLX4 abaixa, porque o
        // knob e da placa), com um minimo de 20% para nunca sumir (decisao do DJ, opcao "b").
        nvdaVoice.mixInto (out, h, h + 1, start, n, NvdaVoice::gainForPhones (pv));

        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::clip (out.getWritePointer (h + ch, start), out.getReadPointer (h + ch, start), -1.0f, 1.0f, n);
    }
    else
    {
        // Sem saida de fone: o metronomo vai para as caixas (o DJ foi avisado ao ligar).
        for (int ch = 0; ch < juce::jmin (2, outChannels - m); ++ch)
            out.addFrom (m + ch, start, clickBuffer, ch, 0, n);
    }

    // Mede o volume que sai, para o DJ avatar dancar no ritmo.
    float peak = 0.0f;

    for (int ch = 0; ch < 2; ++ch)
        peak = juce::jmax (peak, masterBuffer.getRMSLevel (ch, 0, n));

    meter.level.store (peak);

    // O nivel de cada deck, para os medidores "Nivel A" e "Nivel B" do mixer (beta2).
    for (int d = 0; d < 2; ++d)
        meter.deck[d].store (juce::jmax (deckBuffers[d].getRMSLevel (0, 0, n), deckBuffers[d].getRMSLevel (1, 0, n)));
}

bool MainComponent::applyLimiter (juce::AudioBuffer<float>& buffer, int n, float& gain, float& lastGain)
{
    // Abaixa o volume so o necessario, e volta devagar.
    const float peak = buffer.getMagnitude (0, n);
    const float ceiling = 0.97f;
    bool limited = false;

    if (peak * gain > ceiling)
    {
        gain = ceiling / peak;
        limited = true;
    }
    else
    {
        gain = juce::jmin (1.0f, gain + (1.0f - gain) * 0.02f + 0.0005f);
    }

    buffer.applyGainRamp (0, n, lastGain, gain);
    lastGain = gain;

    // Seguranca final: nunca passa do maximo.
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
        juce::FloatVectorOperations::clip (buffer.getWritePointer (ch), buffer.getReadPointer (ch), -1.0f, 1.0f, n);

    return limited;
}

void MainComponent::releaseResources()
{
    engineA.output().releaseResources();
    engineB.output().releaseResources();
}

juce::String MainComponent::clockText (const juce::Time& t)
{
    return t.formatted ("%H:%M");
}

void MainComponent::chooseFileWhenKeysReleased (DeckPanel& deck, int triesLeft)
{
    // O Explorer so abre depois que o DJ solta o Ctrl ou o Alt: soltar o Alt ja dentro da janela
    // do Explorer liga o menu dela, e o NVDA falava coisas soltas ("esquerda") antes da lista.
    const auto held = juce::ModifierKeys::getCurrentModifiersRealtime();

    if (triesLeft > 0 && (held.isAltDown() || held.isCtrlDown()))
    {
        Queda::depois (30, "Escolher arquivo: esperar soltar Ctrl ou Alt", [safe = juce::Component::SafePointer<MainComponent> (this), d = &deck, triesLeft]
        {
            if (safe != nullptr)
                safe->chooseFileWhenKeysReleased (*d, triesLeft - 1);
        });
        return;
    }

    deck.chooseFile();
}

// Play e Stop da lista do Auto-CAF, sem abrir a janela (Ctrl+F4 e o botao Assistant da Inpulse 500).
// No Stop, a musica continua.
void MainComponent::autoCafPlayStop()
{
    if (autoCaf.isRunning())
    {
        autoCaf.stop (false);
        announce (tr (Txt::AutoCafOff));
    }
    else if (autoCaf.playlist.isEmpty())
        announce (tr (Txt::AutoCafNoList));
    else
    {
        autoCaf.created = true;
        autoCaf.start();     // o Auto-CAF fala a primeira faixa (ou por que nao comecou)
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    SlowLog::lastAction() = juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " tecla " + key.getTextDescription();
    SlowLog::noteKey (key.getTextDescription());

    // Teclas de funcao: com Alt, sao do Windows (Alt+F4 fecha o programa).
    if (mods.isAltDown() && key.getKeyCode() >= juce::KeyPress::F1Key && key.getKeyCode() <= juce::KeyPress::F12Key)
        return false;

    if (key.getKeyCode() == juce::KeyPress::F1Key)
    {
        // F1: fala so os atalhos do modo atual. F1 duas vezes seguidas: a lista completa de atalhos.
        const double now = juce::Time::getMillisecondCounterHiRes();

        if (now - lastF1Ms < 600.0)
        {
            lastF1Ms = 0.0;
            silenceSpeech();
            showHelp();
        }
        else
        {
            lastF1Ms = now;
            announce (KeyModes::help (keyMode));
        }

        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F2Key)
    {
        // Shift+F2: diagnostico do audio (e zera a contagem). F2 sozinho fica livre para o futuro
        // (o Audio esta no Config, F3).
        if (mods.isShiftDown())
        {
            announce (audioDiagnosis (true));
            return true;
        }

        return false;
    }
    if (key.getKeyCode() == juce::KeyPress::F11Key)
    {
        // F11: proximo modo; Shift+F11: modo anterior; Ctrl+F11: diz o modo atual.
        if (mods.isCtrlDown())
            announce (KeyModes::name (keyMode));
        else
            changeKeyMode (mods.isShiftDown() ? -1 : 1);

        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F12Key && ! mods.isAnyModifierKeyDown())
    {
        announce (clockText (juce::Time::getCurrentTime()));     // F12: que horas sao
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F3Key)  { showConfig();        return true; }
    if (key.getKeyCode() == juce::KeyPress::F5Key)  { showLibrary();       return true; }
    if (key.getKeyCode() == juce::KeyPress::F6Key)  { showShowMe();        return true; }
    if (key.getKeyCode() == juce::KeyPress::F7Key && ! mods.isAnyModifierKeyDown())
    {
        autoCaf.playNextNow();      // F7: Auto-CAF, proxima faixa ja (Modo Desfile no Config)
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F4Key)
    {
        if (mods.isShiftDown())
            announce (autoCaf.describeRemaining());   // Shift+F4: onde esta e quanto falta
        else if (mods.isCtrlDown())
        {
            // Ctrl+F4: Play e Stop da lista do Auto-CAF, sem abrir a janela. No Stop, a musica continua.
            autoCafPlayStop();
        }
        else
            return false;       // F4 sozinho fica livre para o futuro (o Auto-CAF esta no Config, F3)

        return true;
    }

    const int code = key.getKeyCode();

    // Atalhos diretos para os modos, como no MallMuzik: Shift+S Sampler, Shift+L Loop, Shift+B BPM,
    // Shift+V Volume, Shift+H Hot Cue, Shift+Q Equalizador, Shift+E Efeitos, Shift+A Avanco.
    if (mods.isShiftDown() && ! mods.isCtrlDown() && ! mods.isAltDown())
    {
        const int direct = KeyModes::directMode (code);

        if (direct >= 0)
        {
            keyMode = direct;
            announce (KeyModes::name (keyMode));
            return true;
        }
    }

    // Stems (etapa 1, beta5): Ctrl+Shift+S prepara os stems da faixa do Deck A; Alt+Shift+S, do B.
    // Antes dos modos: em nenhum deles o Shift+S tinha funcao.
    if (mods.isCtrlDown() != mods.isAltDown() && mods.isShiftDown()
         && juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code) == 'S')
    {
        pedirStems (mods.isCtrlDown() ? 0 : 1);
        return true;
    }

    // Ctrl (Deck A) ou Alt (Deck B) + numero ou letra: depende do modo (F11).
    {
        const auto upper = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code);

        if (((code >= '0' && code <= '9') || (upper >= 'A' && upper <= 'Z')) && handleModeKey (upper, mods))
            return true;
    }

    // Tirar o disco (como no MallMuzik): Ctrl+U no Deck A, Alt+U no Deck B.
    // Pre-escuta no fone: Ctrl+H no Deck A, Alt+H no Deck B.
    if (mods.isCtrlDown() != mods.isAltDown() && ! mods.isShiftDown())
    {
        auto& deck = mods.isCtrlDown() ? deckA : deckB;
        const auto upper = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code);

        if (upper == 'U') { deck.unload(); return true; }
        if (upper == 'H') { announce (deck.toggleHeadphoneCue (hasPhonesOutput())); return true; }
    }

    // Carregar faixa, como no MallMuzik: Ctrl+L no Deck A, Alt+L no Deck B.
    if ((code == 'L' || code == 'l') && ! mods.isShiftDown())
    {
        if (mods.isCtrlDown() != mods.isAltDown())
        {
            chooseFileWhenKeysReleased (mods.isCtrlDown() ? deckA : deckB);
            return true;
        }
    }

    // Sampler: Ctrl+1 a Ctrl+8 sao os pads da pagina atual (o que fazem depende do modo).
    // Ctrl+Shift+numero e o Shift + pad (para o som no modo Stutter).
    if (mods.isCtrlDown() && ! mods.isAltDown() && code >= '1' && code <= '8')
    {
        const int pad = code - '1';
        const int slot = sampler.slotForPad (pad);

        if (! sampler.hasSound (slot))
        {
            if (! mods.isShiftDown())
                announce (tr (Txt::SlotEmpty, Sampler::slotName (slot)));
        }
        else if (! keyPadDown[(size_t) pad])      // a tecla segurada se repete: so o primeiro toque vale
        {
            keyPadDown[(size_t) pad] = true;
            sampler.press (slot, mods.isShiftDown());
        }

        return true;
    }

    // Paginas do sampler: Ctrl+Page Down (proxima) e Ctrl+Page Up (anterior).
    if (mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown()
        && (code == juce::KeyPress::pageDownKey || code == juce::KeyPress::pageUpKey))
    {
        announce (sampler.changePage (code == juce::KeyPress::pageDownKey ? 1 : -1));
        return true;
    }

    // Tom do sampler: Alt+Menos baixa, Alt+Igual sobe, Alt+0 volta ao original.
    // Volume do sampler: Shift+Menos diminui, Shift+Igual aumenta.
    // Vale a tecla do teclado principal (menos/hifen e igual/mais) e tambem as do teclado numerico.
    // O Windows pode entregar essas teclas de jeitos diferentes, conforme o teclado (ABNT2, notebook):
    // por isso confere o codigo da tecla, o caractere e o codigo do Windows.
    {
        const auto ch = key.getTextCharacter();
        const bool minusKey = code == '-' || code == '_' || code == 0xBD || code == juce::KeyPress::numberPadSubtract
                              || ch == '-' || ch == '_';
        const bool plusKey  = code == '=' || code == '+' || code == 0xBB || code == juce::KeyPress::numberPadAdd
                              || ch == '=' || ch == '+';

        if ((minusKey || plusKey) && ! mods.isCtrlDown())
        {
            const int direction = plusKey ? 1 : -1;

            if (mods.isAltDown() && ! mods.isShiftDown())
            {
                announce (sampler.nudgePitch (direction));
                return true;
            }

            if (mods.isShiftDown() && ! mods.isAltDown())
            {
                announce (sampler.nudgeVolume (direction));
                return true;
            }
        }

        // Alt+0 (tom do sampler original) agora e do modo Sampler: ver handleModeKey.
    }

    // Backspin: Ctrl+E (Deck A) e Ctrl+I (Deck B), sem aviso falado.
    if (mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown())
    {
        if (code == 'E' || code == 'e') { deckA.backspin(); return true; }
        if (code == 'I' || code == 'i') { deckB.backspin(); return true; }
    }

    // Equalizador: agora no modo Equalizador (F11), com Ctrl (Deck A) ou Alt (Deck B) + 1 a 6.

    // Barra de espaco: tap no deck que esta tocando (bata no ritmo, 4 vezes ou mais).
    if (code == juce::KeyPress::spaceKey && ! mods.isAnyModifierKeyDown())
    {
        // Barra de espaco segurada: o Windows repete a tecla sozinho. So conta quando ela e solta e
        // apertada de novo (antes, a repeticao a cada 200 ms parecia batidas de 300 BPM).
        if (isKeyRepeat (juce::KeyPress::spaceKey))
            return true;

        const double now = juce::Time::getMillisecondCounterHiRes();

        // Durante uma sequencia de batidas, o deck nao muda.
        if (tapDeck < 0 || now - lastTapMs > 2000.0)
            tapDeck = playingDeck();

        lastTapMs = now;
        silenceSpeech();     // o NVDA nao fica falando "espaço" a cada batida

        if (tapDeck < 0)
            announce (tr (Txt::TapNoDeck));
        else
            (tapDeck == 0 ? deckA : deckB).tap();

        return true;
    }

    // Ctrl+Shift+B: analisa de novo o BPM das faixas carregadas (uma ou as duas).
    if ((code == 'B' || code == 'b') && mods.isCtrlDown() && mods.isShiftDown() && ! mods.isAltDown())
    {
        reanalyseAll();
        return true;
    }

    // Ctrl+F (Smart Fader) saiu na 0.77-beta1, a pedido do DJ (07/12): parecido demais com o Shift+F
    // (pasta padrao), e o Ctrl+F ja e a busca da Biblioteca. O Smart Fader continua no botao da barra de
    // cima, no SMART FADER da DDJ-FLX4 e em qualquer botao ensinado no Mapeamento.

    // Metronomo: no modo BPM, Ctrl+M (Deck A) e Alt+M (Deck B).

    // Ajuste fino do grid, 5 ms por toque: Ctrl+seta esquerda e direita (Deck A), Alt+setas (Deck B).
    // A seta para a esquerda adianta as batidas, a da direita atrasa. (Alt+N e do NVDA: saiu das letras.)
    if ((code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        && mods.isCtrlDown() != mods.isAltDown() && ! mods.isShiftDown())
    {
        (mods.isCtrlDown() ? deckA : deckB).nudgeGrid (code == juce::KeyPress::leftKey ? -5.0 : 5.0);
        return true;
    }

    // Letras e numeros sem Ctrl/Alt (assim nao brigamos com os atalhos do NVDA e do Windows).
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (mods.isShiftDown())
        return false;

    // Avancar, tempo, sync, descarregar e fone sairam das letras: estao nos modos Avanco, BPM e Sync
    // e em Ctrl/Alt+U e Ctrl/Alt+H (pedido do DJ: sem atalhos repetidos).
    switch (c)
    {
        // Deck A
        case 'q': deckA.togglePlay();                     return true;
        // Cue segurado: a repeticao do Windows nao manda calar o NVDA de novo (30 vezes por
        // segundo, ele ficava mudo enquanto o W ou o O estivesse apertado).
        case 'w': if (! isKeyRepeat ('W')) { silenceSpeech(); deckA.cue(); } return true;
        case 'd': deckA.announceStatus();                 return true;
        case 's': deckA.speakRemaining();                 return true;     // tempo restante (como o F1 do MallMuzik)
        // Os numeros sozinhos nao fazem nada (pedido do DJ: um dedo escapando nao liga efeito).
        // Efeitos e volume ficam nos modos Efeitos e Volume (F11).

        // Deck B
        case 'p': deckB.togglePlay();                     return true;
        case 'o': if (! isKeyRepeat ('O')) { silenceSpeech(); deckB.cue(); } return true;
        case 'j': deckB.announceStatus();                 return true;
        case 'k': deckB.speakRemaining();                 return true;     // tempo restante (como o F2 do MallMuzik)

        // BPM falado: A no Deck A, L no Deck B (em espelho: A S D na mao esquerda, L K J na direita).
        // O B ficou livre.
        case 'a': deckA.speakBpm();                       return true;
        case 'l': deckB.speakBpm();                       return true;

        // Crossfader
        case 'g': mixerPanel.nudgeCrossfader (-xfaderStep); return true;
        case 'h': mixerPanel.nudgeCrossfader (xfaderStep);  return true;
        case 'c': mixerPanel.centreCrossfader();            return true;

        default:
            break;
    }

    return false;
}

void MainComponent::micCommand (const KeyModes::Command& cmd)
{
    using C = KeyModes::Command;

    if (micInputs.load() <= 0)
    {
        announce (tr (Settings::micEnabled() ? Txt::MicNotFound : Txt::MicOffInConfig));
        return;
    }

    auto signedDb = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v); };

    switch (cmd.kind)
    {
        case C::micReverb:      announce (tr (mic.toggleReverb() ? Txt::MicReverbOn : Txt::MicReverbOff)); break;
        case C::micEcho:        announce (tr (mic.toggleEcho() ? Txt::MicEchoOn : Txt::MicEchoOff)); break;
        case C::micVolume:      announce (tr (Txt::MicVolume, signedDb (mic.nudgeVolume ((int) cmd.amount)))); break;
        case C::micPitch:
        {
            const int p = mic.nudgePitch ((int) cmd.amount);
            announce (p == 0 ? tr (Txt::MicPitchOriginal) : tr (Txt::MicPitch, signedDb (p)));
            break;
        }
        case C::micEffectsOff:  mic.effectsOff(); announce (tr (Txt::MicEffectsOff)); break;
        case C::micMute:        announce (tr (mic.toggleMute() ? Txt::MicMuted : Txt::MicOn)); break;
        default: break;
    }
}

void MainComponent::changeKeyMode (int direction)
{
    keyMode = KeyModes::step (keyMode, direction);
    announce (KeyModes::name (keyMode));     // so o nome: "Efeitos", "Volume", "BPM"...
}

bool MainComponent::handleModeKey (int key, const juce::ModifierKeys& mods)
{
    return handleModeCommand (KeyModes::resolveKey (keyMode, key, mods.isCtrlDown(), mods.isAltDown(), mods.isShiftDown()));
}

bool MainComponent::handleModeCommand (const KeyModes::Command& cmd)
{
    // O que a tecla do modo faz. Os botoes da tela para o mouse (beta2) chamam por aqui tambem,
    // para o clique fazer exatamente o mesmo que a tecla.
    using C = KeyModes::Command;
    auto& deck = cmd.deck == 0 ? deckA : deckB;

    switch (cmd.kind)
    {
        case C::none:        return false;
        case C::swallow:     return true;
        case C::beatLoop:    deck.beatLoop (cmd.amount);    break;
        case C::loopInOut:   deck.loopInOut();              break;
        case C::reloop:      deck.reloopOnly();             break;
        case C::loopHalf:    deck.loopResize (0.5);         break;
        case C::loopDouble:  deck.loopResize (2.0);         break;
        case C::exitLoop:    deck.exitLoop();               break;
        case C::hotCue:      deck.hotCue (cmd.param, false, true); break;
        case C::hotCueErase: deck.hotCue (cmd.param, true, true); break;
        case C::eqNudge:     deck.nudgeEq ((DeckEffects::Band) cmd.param, (int) cmd.amount); break;
        case C::eqReset:     deck.resetEq();                break;
        case C::effect:      deck.toggleEffect ((DeckEffects::Effect) cmd.param); break;
        case C::effectsOff:  deck.effectsOff();             break;
        case C::brake:       deck.brake();                  break;
        case C::filterFade:  deck.filterFade();             break;
        case C::samplerPitchReset: announce (sampler.resetPitch()); break;
        case C::samplerGroupVolume: announce (sampler.nudgeGroupVolume (cmd.param, (int) cmd.amount)); break;
        case C::samplerOutput:
            if (! hasPhonesOutput())
                announce (tr (Txt::NoPhonesSampler));
            else
            {
                samplerPhonesOnly.store (! samplerPhonesOnly.load());
                announce (tr (samplerPhonesOnly.load() ? Txt::SamplerPhonesOnly : Txt::SamplerMasterAndPhones));
            }
            break;
        case C::volumeNudge: mixerPanel.nudgeVolume (cmd.deck, cmd.amount * volumeStep); break;
        case C::phonesNudge:
        {
            // Mesma curva do knob do fone da controladora.
            const double knob = juce::jlimit (0.0, 1.0, std::sqrt ((double) phonesVolume.load()) + cmd.amount * volumeStep / 100.0);
            phonesVolume.store ((float) (knob * knob));
            announce (tr (Txt::PhonesVolumeValue, juce::roundToInt (knob * 100.0)));
            break;
        }

        case C::masterNudge:
        {
            // Mesma curva do knob master da controladora (posicao ao quadrado).
            const double knob = juce::jlimit (0.0, 1.0, std::sqrt ((double) masterVolume.load()) + cmd.amount * volumeStep / 100.0);
            masterVolume.store ((float) (knob * knob));
            announce (tr (Txt::MasterValue, juce::roundToInt (knob * 100.0)));
            break;
        }
        case C::tempoNudge:  deck.nudgeTempoBpm (cmd.amount * bpmStep); break;
        case C::tempoReset:  deck.resetTempo();             break;
        case C::keyShift:    deck.shiftKey ((int) cmd.amount); break;
        case C::keyLock:     deck.toggleKeyLock();          break;
        case C::keySpeak:    deck.speakKey();               break;

        // Modo Microfone (o microfone nao e de um deck).
        case C::micReverb:
        case C::micEcho:
        case C::micVolume:
        case C::micPitch:
        case C::micEffectsOff:
        case C::micMute:
            micCommand (cmd);
            break;
        case C::bpmScale:    deck.scaleBpm (cmd.amount);    break;
        case C::metronome:   deck.toggleMetronome (hasPhonesOutput()); break;
        case C::seekBy:      deck.seek (cmd.amount * seekStep); break;
        case C::toStart:     deck.jumpToStart();            break;
        case C::syncDeck:
            if (cmd.deck == 0) { deckB.releaseSyncLockWith (engineA); deckA.syncTo (engineB, "B"); }
            else               { deckA.releaseSyncLockWith (engineB); deckB.syncTo (engineA, "A"); }
            break;
        case C::downbeatShift: deck.shiftDownbeat ((int) cmd.amount); break;
        case C::downbeatHere:  deck.downbeatHere();       break;
        case C::gridPosition:  deck.speakGridPosition();  break;
        case C::reanalyse:     deck.reanalyseBpm();       break;
        case C::recordStart: recordStart(); break;
        case C::recordStop:  recordStop();  break;
        case C::recordTime:  announce (recordStatus()); break;
        case C::keyReset:
        {
            // Ctrl+K: o tom original no deck que esta tocando (com os dois, o que mais se ouve).
            const int d = playingDeck();

            if (d < 0)
                announce (tr (Txt::NoDeckPlaying));
            else
                (d == 0 ? deckA : deckB).resetKey();
            break;
        }
        case C::syncOff:
        {
            const int d = playingDeck();

            if (d < 0)
                announce (tr (Txt::NoDeckPlaying));
            else
                (d == 0 ? deckA : deckB).syncOff();
            break;
        }
    }

    return true;
}

void MainComponent::recordStart()
{
    if (recorder.getState() != Recorder::State::idle)
    {
        announce (recordStatus());
        return;
    }

    auto* device = deviceManager.getCurrentAudioDevice();
    const double rate = device != nullptr ? device->getCurrentSampleRate() : 0.0;

    if (rate <= 0.0)
    {
        announce (tr (Txt::AudioNotRunning));
        return;
    }

    const bool anyPlaying = engineA.isPlaying() || engineB.isPlaying();
    const bool wait = Settings::recordWaitForPlay() && ! anyPlaying;

    if (! recorder.start (Settings::recordFolder(), rate, wait))
    {
        announce (tr (Txt::RecordCantCreate, Settings::recordFolder().getFullPathName()));
        return;
    }

    lastRecorderState = recorder.getState();
    announce (tr (wait ? Txt::RecordWaiting : Txt::Recording));
}

void MainComponent::recordStop()
{
    if (recorder.getState() == Recorder::State::idle)
    {
        announce (tr (Txt::NoRecording));
        return;
    }

    const double secs = recorder.seconds();
    const auto saved = recorder.stop();
    lastRecorderState = Recorder::State::idle;

    if (saved == juce::File())
        announce (tr (Txt::RecordCancelled));
    else
        announce (tr (Txt::RecordSaved, timeForSpeech (secs)));
}

juce::String MainComponent::recordStatus() const
{
    switch (recorder.getState())
    {
        case Recorder::State::waiting:   return tr (Txt::RecordWaiting);
        case Recorder::State::recording: return tr (Txt::RecordingFor, timeForSpeech (recorder.seconds()));
        case Recorder::State::idle:      break;
    }

    return tr (Txt::NoRecording);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (restoringDevice)
        return;

    checkPreferredCard();
}

void MainComponent::checkPreferredCard()
{
    // Depois que a mudanca termina, confere se a placa preferida apareceu
    // (a da controladora que acabou de ser ligada, por exemplo).

    // Ligar uma controladora, um fone Bluetooth ou a TV do HDMI faz o Windows avisar varias vezes
    // seguidas. Antes, cada aviso virava uma varredura inteira das placas de som - e cada varredura
    // deixa a janela parada enquanto o Windows responde. Agora os avisos da mesma leva viram uma so.
    if (cardCheckPending)
        return;

    cardCheckPending = true;
    juce::Component::SafePointer<MainComponent> safe (this);
    Queda::depois (1500, "Placa de som: conferir a troca", [safe]
    {
        if (safe == nullptr)
            return;

        safe->cardCheckPending = false;

        if (safe->restoringDevice)
            return;

        const juce::ScopedValueSetter<bool> guard (safe->restoringDevice, true);
        juce::String name;
        {
            const SlowLog::Scope slow ("abrir a placa de som");
            name = AudioMemory::restorePreferred (safe->deviceManager);
            AudioMemory::applyMic (safe->deviceManager);     // a placa nova tambem traz o microfone dela
        }

        // Que placa ficou com o som, depois da mudanca (beta3): se ela caiu, aparece aqui.
        {
            auto* dev = safe->deviceManager.getCurrentAudioDevice();
            const auto agora = dev != nullptr ? dev->getName() : juce::String ("nenhuma (sem som)");

            if (agora != safe->ultimaPlacaAnotada)
            {
                SlowLog::noteEvent ("placa de som: " + agora
                                    + (safe->ultimaPlacaAnotada.isNotEmpty() ? " (antes: " + safe->ultimaPlacaAnotada + ")" : juce::String()));
                safe->ultimaPlacaAnotada = agora;
            }
        }

        // A placa de uma controladora nao precisa de aviso: a controladora ja avisou que foi conectada.
        // Os detalhes (driver, taxa, buffer) ficam no Shift+F2 e na secao Audio.
        if (name.isNotEmpty() && ! AudioMemory::belongsToController (name))
            announce (tr (Txt::CardConnected, name), false);
    });
}

void MainComponent::globalFocusChanged (juce::Component* focused)
{
    if (focused != nullptr && focused != this && isParentOf (focused))
    {
        lastFocus = focused;
        lastFocusName = focused->getTitle().isNotEmpty() ? focused->getTitle() : focused->getName();
        jaTeveFoco = true;
    }
}

bool MainComponent::focusIsLost() const
{
    auto* window = getTopLevelComponent();
    auto* peer = window != nullptr ? window->getPeer() : nullptr;

    // So quando o Windows diz que a janela principal tem o foco e nenhuma janela do programa esta por cima.
    if (peer == nullptr || ! peer->isFocused() || juce::Component::getCurrentlyModalComponent() != nullptr)
        return false;

    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused == nullptr || focused == window || ! focused->isShowing();
}

void MainComponent::guardFocus()
{
    if (! focusIsLost())
    {
        focusLostChecks = 0;
        return;
    }

    // Meio segundo sem nenhum controle em foco (passagens rapidas de um controle a outro nao contam).
    if (++focusLostChecks < 2)
        return;

    focusLostChecks = 0;
    const bool backToLast = lastFocus != nullptr && lastFocus->isShowing() && isParentOf (lastFocus.getComponent());

    if (backToLast)
        lastFocus->grabKeyboardFocus();
    else
        deckA.focusFirstControl();

    // Na abertura da janela ainda nao houve foco nenhum: poe o foco no Deck A e pronto, sem anotar
    // no relatorio. So interessa o foco que se perde com o programa ja em uso.
    if (! jaTeveFoco)
        return;

    SlowLog::write ("foco perdido (o NVDA so via a janela); voltou para "
                        + (backToLast && lastFocusName.isNotEmpty() ? lastFocusName : juce::String ("o Deck A")), 500.0);
}

bool MainComponent::KeyRescue::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused != nullptr && focused != owner.getTopLevelComponent())
        return false;   // a tecla ja passou pela janela principal pelo caminho normal

    owner.focusLostChecks = 1;
    owner.guardFocus();
    return owner.keyPressed (key);
}

bool MainComponent::KeyRescue::keyStateChanged (bool isKeyDown, juce::Component*)
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused != nullptr && focused != owner.getTopLevelComponent())
        return false;

    return owner.keyStateChanged (isKeyDown);
}

void MainComponent::conferirAvisoSemSom()
{
    auto estado = [] (const DeckEngine& e)
    {
        AvisoSemSom::Deck d;
        d.tocando = e.isLoaded() && e.isPlaying();
        d.fone = e.isHeadphoneCue();
        d.volume = e.channelVolume();
        d.crossfader = e.crossfaderGain();
        return d;
    };

    const auto texto = avisoSemSom.verificar (estado (engineA), estado (engineB), masterVolume.load(), autoCaf.isRunning(),
                                              juce::Time::getMillisecondCounterHiRes() / 1000.0);

    if (texto.isNotEmpty())
    {
        announce (texto, false);
        SlowLog::noteEvent ("aviso: " + texto);
    }
}

void MainComponent::conferirVoicemeeter()
{
    // A placa do Voicemeeter so leva o som as caixas com o programa dele aberto. Fala uma vez; volta
    // a valer depois que o Voicemeeter abrir ou a placa mudar.
    const auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr || ! AvisoSemSom::placaDoVoicemeeter (device->getName()) || platform::voicemeeterRunning())
    {
        voicemeeterAvisado = false;
        return;
    }

    if (voicemeeterAvisado)
        return;

    voicemeeterAvisado = true;
    announce (tr (Txt::AvisoVoicemeeterFechado), false);
    SlowLog::noteEvent ("aviso: placa do Voicemeeter com o programa fechado");
}

void MainComponent::timerCallback()
{
    Watchdog::beatIfRunning();      // o vigia da janela sabe que ela esta viva

    if (const auto abertura = Abertura::termina(); abertura.isNotEmpty())
        SlowLog::noteEvent (abertura);
    retratoParaSuporte();

    // As teclas que chegam a janela sem controle em foco tambem valem (e o foco volta).
    if (keyRescueWindow == nullptr)
        if (auto* window = getTopLevelComponent(); window != nullptr && window != this)
        {
            keyRescueWindow = window;
            window->addKeyListener (&keyRescue);
        }

    if (++focusTicks % 4 == 0)
        guardFocus();

    // A cada 3 s: leitor de tela (tela leve) e o desenho pelo processador (beta3).
    // Stems (etapa 2): a cada meio segundo, os decks conferem se a faixa tem stems para carregar.
    // Stems com deck tocando: so uma separacao trabalha (decisao do DJ, 15/12).
    Stems::Separador::algumDeckTocando (engineA.isPlaying() || engineB.isPlaying());

    if (++stemsTicks >= 8)
    {
        stemsTicks = 0;
        atualizaStemsDosDecks();
    }

    // Teste dos stems: fala 25, 50 e 75 por cento (sem cortar o que o NVDA estiver falando).
    if (stems.rodando())
    {
        const int quarto = (int) (stems.progresso() * 4.0f);

        if (quarto > stemsFalado && quarto < 4)
        {
            stemsFalado = quarto;
            announce (tr (Txt::StemsPorcento, quarto * 25), false);
        }
    }

    if (++avisoSemSomTicks >= 8)
    {
        avisoSemSomTicks = 0;
        conferirAvisoSemSom();
    }

    if (++telaTicks >= 48)
    {
        telaTicks = 0;
        conferirDesenhoDaTela();
        conferirVoicemeeter();
    }

    // Voz do NVDA no fone: o canal so fica aberto com a opcao ligada e um fone para onde mandar.
    if (++nvdaVoiceCheck >= 8)
    {
        nvdaVoiceCheck = 0;

        // So na placa de uma controladora. Com o cabo solto, o som vai para a placa do notebook: os
        // canais 3 e 4 dela nao chegam a lugar nenhum, e o NVDA ficava mudo. Ai a voz volta ao NVDA.
        const auto* device = deviceManager.getCurrentAudioDevice();
        const auto cardName = device != nullptr ? device->getName() : juce::String();

        // A controladora religada pode aparecer como placa antes de aparecer como MIDI: sem achar,
        // confere de novo a cada 5 segundos.
        if (cardName != voiceCardName || (! voiceCardIsController && ++voiceCardRecheck >= 10))
        {
            voiceCardRecheck = 0;
            voiceCardName = cardName;
            voiceCardIsController = cardName.isNotEmpty() && AudioMemory::belongsToController (cardName);
        }

        nvdaVoice.setEnabled (Settings::nvdaVoiceInPhones() && hasPhonesOutput() && voiceCardIsController);
    }

    // A tela ficou parada? (o timer deveria chegar 16 vezes por segundo). O relogio do vigia nao anda
    // com o computador suspenso: antes, deixar o notebook dormir com o CAF-DJ aberto virava uma "tela
    // parada" de quase uma hora no lentidao.txt.
    {
        const double now = (double) Watchdog::now();

        if (lastTimerMs > 0.0 && now - lastTimerMs > 1500.0)
        {
            const double ms = now - lastTimerMs;
            SlowLog::write ("tela parada (a janela nao respondeu)" + recordingContext(), ms);
            SlowLog::last() = tr (Txt::ScreenFrozenAt, juce::Time::getCurrentTime().formatted ("%H:%M"),
                                  juce::String (ms / 1000.0, 1).replaceCharacter ('.', ','));
        }

        lastTimerMs = now;
    }

    // O NVDA demorando para responder uma fala. Agora isso nao trava mais o programa (a fala sai
    // numa thread propria), mas tem que aparecer no relatorio: leitor de tela engasgado era um
    // congelamento sem explicacao.
    {
        const double esperando = speechWaitingMs();

        if (esperando > 2000.0 && ! speechWasSlow)
        {
            speechWasSlow = true;
            SlowLog::write ("o NVDA nao respondeu a fala (o programa seguiu funcionando)", esperando);
        }
        else if (esperando <= 0.0)
        {
            speechWasSlow = false;
        }
    }

    // O som travou (um bloco de audio levou 200 ms ou mais): fica no lentidao.txt, junto da tela parada.
    if (const double stall = audioStallMs.exchange (0.0); stall > 0.0)
        {
        const auto background = SlowLog::backgroundAround();
        SlowLog::write ("som travado (um bloco de audio demorou)"
                            + (background.isNotEmpty() ? "; em segundo plano: " + background : juce::String()), stall);
    }

    // A leitura da musica no disco demorou (HD ocupado, antivirus, pendrive): o deck pode ter falhado.
    if (const double read = ReadAheadSource::takeSlowRead(); read > 0.0)
    {
        const auto background = SlowLog::backgroundAround();
        SlowLog::write ("disco lento (ler um trecho da musica demorou)"
                            + (background.isNotEmpty() ? "; em segundo plano: " + background : juce::String())
                            + recordingContext(), read);
    }

    // Transicao do DJ: a outra faixa passou a ser a que mais se ouve (e ficou assim por 1,5 s).
    // O DJ avatar comemora.
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const int dominant = playingDeck();

        if (dominant != airCandidate)
        {
            airCandidate = dominant;
            airSinceMs = now;
        }
        else if (dominant >= 0 && dominant != onAirDeck && now - airSinceMs > 1500.0)
        {
            if (onAirDeck >= 0)
                meter.transitions.fetch_add (1);

            onAirDeck = dominant;
        }
    }

    mixerPanel.atualizaTelaMouse();
    atualizaBarraDeCima();

    // A gravacao estava esperando o Play e comecou de verdade.
    {
        const auto rs = recorder.getState();

        if (lastRecorderState == Recorder::State::waiting && rs == Recorder::State::recording)
            announce (tr (Txt::RecordStarted), false);

        lastRecorderState = rs;
    }

    // Atraso da placa, para o tap cair na batida que o DJ ouviu.
    if (auto* device = deviceManager.getCurrentAudioDevice())
        if (device->getCurrentSampleRate() > 0.0)
            DeckPanel::outputLatencySeconds = (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples())
                                              / device->getCurrentSampleRate();

    // A forma de onda anda 16 vezes por segundo; os textos so 4 vezes, para nao pesar.
    const bool updateText = (++timerTicks % 4) == 0;

    // Sync do sampler: os loops acompanham o BPM da faixa que esta tocando.
    if (updateText)
    {
        const int d = playingDeck();
        const auto& e = d == 0 ? engineA : engineB;

        if (d >= 0 && e.getBeats().known())
            sampler.updateSync (e.currentBpm());
    }
    deckA.refresh (updateText);
    deckB.refresh (updateText);
    autoCaf.update();
    // Pitch bend da controladora seguro (0.75-beta5): empurra a cada quadro, como Empurrar/Frear da tela.
    // 2.5 por quadro (0.77-beta2, pedido do DJ em 09/12: com 1.5 o efeito era quase imperceptivel). Com o
    // decaimento de 0.55 por quadro, fica entre uns 3% e 5,5% (antes entre 1,8% e 3,3%).
    for (int d = 0; d < 2; ++d)
        if (bendHeld[(size_t) d] != 0 && (d == 0 ? engineA : engineB).isPlaying())
            (d == 0 ? engineA : engineB).nudge (2.5 * bendHeld[(size_t) d]);

    engineA.decayNudge();
    engineB.decayNudge();
    engineA.updateScrub();
    engineB.updateScrub();
    updateShowMeFade();
    engineA.updateCatchUp();
    engineB.updateCatchUp();
}

juce::String MainComponent::helpText()
{
    // Cada linha da Ajuda e uma frase do catalogo (Textos.def, secao Ajuda).
    return juce::String()
        + tr (Txt::HelpInicio01) + "\n"
        + "\n"
        + tr (Txt::HelpInicio02) + "\n"
        + tr (Txt::HelpInicio03) + "\n"
        + tr (Txt::HelpInicio04) + "\n"
        + "\n"
        + tr (Txt::HelpDeckA01) + "\n"
        + tr (Txt::HelpDeckA02) + "\n"
        + tr (Txt::HelpDeckA03) + "\n"
        + tr (Txt::HelpDeckA04) + "\n"
        + tr (Txt::HelpDeckA05) + "\n"
        + tr (Txt::HelpDeckA06) + "\n"
        + tr (Txt::HelpDeckA07) + "\n"
        + tr (Txt::HelpDeckA08) + "\n"
        + tr (Txt::HelpDeckA09) + "\n"
        + tr (Txt::HelpDeckA10) + "\n"
        + "\n"
        + tr (Txt::HelpDeckB01) + "\n"
        + tr (Txt::HelpDeckB02) + "\n"
        + tr (Txt::HelpDeckB03) + "\n"
        + tr (Txt::HelpDeckB04) + "\n"
        + tr (Txt::HelpDeckB05) + "\n"
        + tr (Txt::HelpDeckB06) + "\n"
        + tr (Txt::HelpDeckB07) + "\n"
        + tr (Txt::HelpDeckB08) + "\n"
        + tr (Txt::HelpDeckB09) + "\n"
        + tr (Txt::HelpDeckB10) + "\n"
        + "\n"
        + tr (Txt::HelpModosDoTecladoF1101) + "\n"
        + tr (Txt::HelpModosDoTecladoF1102) + "\n"
        + tr (Txt::HelpModosDoTecladoF1103) + "\n"
        + tr (Txt::HelpModosDoTecladoF1104) + "\n"
        + tr (Txt::HelpModosDoTecladoF1105) + "\n"
        + tr (Txt::HelpModosDoTecladoF1106) + "\n"
        + tr (Txt::HelpModosDoTecladoF1107) + "\n"
        + tr (Txt::HelpModosDoTecladoF1108) + "\n"
        + tr (Txt::HelpModosDoTecladoF1109) + "\n"
        + tr (Txt::HelpModosDoTecladoF1110) + "\n"
        + tr (Txt::HelpModosDoTecladoF1111) + "\n"
        + tr (Txt::HelpModosDoTecladoF1112) + "\n"
        + tr (Txt::HelpModosDoTecladoF1112Tom) + "\n"
        + tr (Txt::HelpModosDoTecladoF1113Mic) + "\n"
        + tr (Txt::HelpModosDoTecladoF1113) + "\n"
        + tr (Txt::HelpModosDoTecladoF1114) + "\n"
        + tr (Txt::HelpModosDoTecladoF1115) + "\n"
        + tr (Txt::HelpModosDoTecladoF1116) + "\n"
        + "\n"
        + tr (Txt::HelpModosDoTecladoF1117) + "\n"
        + tr (Txt::HelpModosDoTecladoF1118) + "\n"
        + tr (Txt::HelpModosDoTecladoF1119) + "\n"
        + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync01) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync02) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync03) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync04) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync05) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync06) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync07) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync08) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync09) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync10) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync11) + "\n"
        + tr (Txt::HelpBpmTapMetronomoESync12) + "\n"
        + "\n"
        + tr (Txt::HelpPreEscutaFone01) + "\n"
        + tr (Txt::HelpPreEscutaFone02) + "\n"
        + tr (Txt::HelpPreEscutaFone03) + "\n"
        + "\n"
        + tr (Txt::HelpControladoraDdjFlx401) + "\n"
        + tr (Txt::HelpControladoraDdjFlx402) + "\n"
        + tr (Txt::HelpControladoraDdjFlx403) + "\n"
        + tr (Txt::HelpControladoraDdjFlx404) + "\n"
        + tr (Txt::HelpControladoraDdjFlx405) + "\n"
        + tr (Txt::HelpControladoraDdjFlx406) + "\n"
        + tr (Txt::HelpControladoraDdjFlx407) + "\n"
        + tr (Txt::HelpControladoraDdjFlx408) + "\n"
        + tr (Txt::HelpControladoraDdjFlx409) + "\n"
        + tr (Txt::HelpControladoraDdjFlx410) + "\n"
        + tr (Txt::HelpControladoraDdjFlx411) + "\n"
        + tr (Txt::HelpControladoraDdjFlx412) + "\n"
        + tr (Txt::HelpControladoraDdjFlx413) + "\n"
        + tr (Txt::HelpControladoraDdjFlx414) + "\n"
        + tr (Txt::HelpControladoraDdjFlx415) + "\n"
        + tr (Txt::HelpControladoraDdjFlx416) + "\n"
        + tr (Txt::HelpControladoraDdjFlx417) + "\n"
        + tr (Txt::HelpControladoraDdjFlx418) + "\n"
        + tr (Txt::HelpControladoraDdjFlx419) + "\n"
        + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul01) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul02) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul03) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHerculBib) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul04) + "\n"
        + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul05) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul06) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul07) + "\n"
        + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul08) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul09) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul10) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul11) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul12) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul13) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul14) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul15) + "\n"
        + tr (Txt::HelpNumarkMixtrackProEHercul16) + "\n"
        + "\n"
        + tr (Txt::HelpMixer01) + "\n"
        + tr (Txt::HelpMixer02) + "\n"
        + tr (Txt::HelpMixer03) + "\n"
        + tr (Txt::HelpMixer04) + "\n"
        + tr (Txt::HelpMixer05) + "\n"
        + "\n"
        + tr (Txt::HelpGeral01) + "\n"
        + tr (Txt::HelpGeral02) + "\n"
        + tr (Txt::HelpGeral03) + "\n"
        + tr (Txt::HelpGeral04) + "\n"
        + tr (Txt::HelpGeral05) + "\n"
        + tr (Txt::HelpGeral06) + "\n"
        + tr (Txt::HelpGeral07) + "\n"
        + tr (Txt::HelpGeral08) + "\n"
        + tr (Txt::HelpGeral09) + "\n"
        + tr (Txt::HelpBibliotecaOrdem) + "\n"
        + tr (Txt::HelpGeral10) + "\n"
        + tr (Txt::HelpGeral11) + "\n"
        + tr (Txt::HelpGeral12) + "\n"
        + "\n"
        + tr (Txt::HelpStems01) + "\n"
        + tr (Txt::HelpStems02) + "\n"
        + tr (Txt::HelpStems03) + "\n"
        + tr (Txt::HelpStems04) + "\n"
        + tr (Txt::HelpStems05) + "\n"
        + tr (Txt::HelpStems06) + "\n"
        + tr (Txt::HelpAnalise01) + "\n"
        + tr (Txt::HelpTags01) + "\n"
        + "\n"
        + tr (Txt::HelpAutoCaf01) + "\n"
        + tr (Txt::HelpAutoCaf02) + "\n"
        + tr (Txt::HelpAutoCaf03) + "\n"
        + tr (Txt::HelpAutoCaf04) + "\n"
        + tr (Txt::HelpAutoCaf05) + "\n"
        + tr (Txt::HelpAutoCaf06) + "\n"
        + tr (Txt::HelpAutoCaf07) + "\n"
        + tr (Txt::HelpAutoCaf08) + "\n"
        + tr (Txt::HelpAutoCaf09) + "\n"
        + tr (Txt::HelpAutoCaf10) + "\n"
        + tr (Txt::HelpAutoCaf11) + "\n"
        + tr (Txt::HelpAutoCaf12) + "\n"
        + tr (Txt::HelpAutoCaf13) + "\n"
        + tr (Txt::HelpAutoCaf14) + "\n"
        + tr (Txt::HelpAutoCaf15) + "\n"
        + "\n"
        + tr (Txt::HelpAutoCaf16) + "\n";
}

void MainComponent::showHelp()
{
    openDialog (new HelpViewer (helpText()), tr (Txt::HelpWindowTitle), this);
}

double MainComponent::secondsToNextBeat()
{
    // Quantize do sampler: a proxima batida do deck que esta tocando (o mais alto, se forem dois).
    const int d = playingDeck();

    if (d < 0)
        return -1.0;

    const auto& e = d == 0 ? engineA : engineB;
    return Beats::secondsToNextBeat (e.getPosition(), e.getBeats(), e.currentBpm());
}

int MainComponent::playingDeck()
{
    const bool a = engineA.isPlaying(), b = engineB.isPlaying();

    if (a && ! b) return 0;
    if (b && ! a) return 1;
    if (! a && ! b) return -1;

    // Os dois tocando: o que mais se ouve nas caixas (volume e crossfader).
    return engineB.getMasterGain() > engineA.getMasterGain() ? 1 : 0;
}

bool MainComponent::isKeyRepeat (int keyCode)
{
    // Se a soltura se perdeu (a janela trocou com a tecla apertada), 1,1 s sem repeticao libera.
    const double now = juce::Time::getMillisecondCounterHiRes();
    const auto it = heldKeys.find (keyCode);
    const bool repeat = it != heldKeys.end() && now - it->second < 1100.0;
    heldKeys[keyCode] = now;
    return repeat;
}

bool MainComponent::keyStateChanged (bool)
{
    // Teclas soltas deixam de ser "seguradas" (a proxima vez que forem apertadas conta de novo).
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
        it = juce::KeyPress::isKeyCurrentlyDown (it->first) ? std::next (it) : heldKeys.erase (it);

    // Cue seguro: ao soltar W (Deck A) ou O (Deck B), a musica volta ao ponto de cue e pausa.
    if (deckA.isCuePreviewing() && ! juce::KeyPress::isKeyCurrentlyDown ('W'))
        deckA.cueReleased();

    if (deckB.isCuePreviewing() && ! juce::KeyPress::isKeyCurrentlyDown ('O'))
        deckB.cueReleased();

    // Sampler: soltou Ctrl+numero (o modo Segurar para o som).
    for (int pad = 0; pad < Sampler::pageSize; ++pad)
        if (keyPadDown[(size_t) pad] && ! juce::KeyPress::isKeyCurrentlyDown ('1' + pad))
        {
            keyPadDown[(size_t) pad] = false;
            sampler.release (sampler.slotForPad (pad));
        }

    return false;
}

bool MainComponent::hasPhonesOutput() const
{
    const int outs = outputChannels.load();
    int m = Settings::masterPairNow() * 2;
    const int h = Settings::phonesPairNow() * 2;

    if (m + 1 >= outs)
        m = 0;

    return h != m && h + 1 < outs;
}

juce::String MainComponent::headMixText (double value) const
{
    const int caixas = juce::roundToInt ((value + 1.0) * 50.0);

    if (caixas <= 2)  return tr (Txt::HeadMixCueOnly);
    if (caixas >= 98) return tr (Txt::HeadMixMasterOnly);

    return tr (Txt::HeadMixValue, 100 - caixas, caixas);
}

void MainComponent::setupController()
{
    ControllerActions a;
    auto deck = [this] (int d) -> DeckPanel& { return d == 0 ? deckA : deckB; };
    auto eng  = [this] (int d) -> DeckEngine& { return d == 0 ? engineA : engineB; };

    a.togglePlay = [deck] (int d) { deck (d).togglePlay(); };
    a.cue        = [deck] (int d) { deck (d).cue(); };
    a.backspin   = [deck] (int d) { deck (d).backspin(); };
    a.brake      = [deck] (int d) { deck (d).brake(); };
    a.filterFade = [deck] (int d) { deck (d).filterFade(); };
    a.transition = [deck] (int d, int style) { deck (d).filterFade (style); };
    a.isFilterFading = [eng] (int d) { return eng (d).getEffects().isFilterFading(); };
    a.toStart    = [deck] (int d) { deck (d).jumpToStart(); };
    a.toEnd      = [deck] (int d) { deck (d).jumpToEnd(); };
    a.cycleTempoRange = [deck] (int d) { return deck (d).cycleTempoRange(); };
    // Hercules RMX 2 pelo manual do VirtualDJ 8 (0.81-beta2).
    a.stepTempoRange = [deck] (int d, int dir)      { return deck (d).stepTempoRange (dir); };
    a.seekBeats      = [deck] (int d, double beats) { deck (d).seekBeats (beats); };
    a.stopAtCueCycle = [deck] (int d)               { deck (d).stopAtCueCycle(); };
    a.beatLoop       = [deck] (int d, double beats) { deck (d).beatLoop (beats); };
    a.hotCueStep     = [deck] (int d, int dir)      { deck (d).hotCueStep (dir); };
    a.memoryStep     = [deck] (int d, int dir)      { deck (d).memoryStep (dir); };
    a.storeCallPoint    = [deck] (int d) { deck (d).storeCallPoint(); };
    a.deleteCalledPoint = [deck] (int d) { deck (d).deleteCalledPoint(); };
    a.isMetronomeOn     = [deck] (int d) { return deck (d).isMetronomeOn(); };
    // SHIFT + Load: a faixa escolhida na Biblioteca vai para o fim da lista do Auto-CAF (no VirtualDJ, a do
    // Automix).
    a.autoCafAdd = [this]() -> juce::String
    {
        const auto track = library.selectedTrack();

        if (track == juce::File())
            return tr (Txt::RmxAutoCafChooseTrack);

        if (autoCaf.playlist.contains (track))
            return tr (Txt::RmxAutoCafAlready);

        autoCaf.playlist.add (track);
        autoCaf.listChanged();
        return tr (Txt::OneAdded, autoCaf.playlist.size()) + (autoCaf.isRunning() ? tr (Txt::AddedToQueue) : juce::String());
    };
    a.tempoRange = [deck] (int d) { return deck (d).tempoRange(); };
    a.censor     = [deck] (int d, bool down) { deck (d).censor (down); };
    a.loopRoll   = [deck] (int d, bool down, double beats) { deck (d).loopRoll (down, beats); };
    a.toggleSlip = [deck] (int d) { deck (d).toggleSlip(); };
    a.keySync    = [this, deck] (int d) { deck (d).keySync (d == 0 ? engineB : engineA); };
    a.ordenarBiblioteca = [this] (int d)
    {
        // SHIFT + LOAD das Pioneer (0.82): deck 1 por BPM, deck 2 por artista; a mesma de novo inverte.
        if (! library.podeOrdenar())
        {
            announce (tr (Txt::OrdemPropriaDaLista));
            return;
        }

        const int alvo = d == 0 ? LibraryBrowser::porBpm : LibraryBrowser::porArtista;
        const auto fala = library.ordem() == alvo ? library.inverterOrdem() : library.ordenar (alvo);

        if (library.onOrdemMudou)
            library.onOrdemMudou();

        announce (fala);
    };
    a.babyScratch = [deck] (int d, bool down, bool noHotCue) { deck (d).babyScratch (down, noHotCue); };
    a.loopAdjust = [deck] (int d, int borda) { return deck (d).loopAdjust (borda); };
    a.hotCueRelease = [deck] (int d, int pad) { deck (d).hotCueRelease (pad); };
    // Faixa anterior (pad da Mixtrack Pro FX, 0.80): a faixa de cima na lista da Biblioteca, so com o deck
    // parado - carregar por cima de uma musica tocando e coisa que o DJ faz de proposito, nao num pad.
    auto vizinha = [this, eng] (int d, int passo)
    {
        if (eng (d).isPlaying())
        {
            announce (tr (passo < 0 ? Txt::PrevTrackStopFirst : Txt::NextTrackStopFirst, d == 0 ? "A" : "B"));
            return;
        }

        library.move (passo);
        loadFromLibrary (d);
    };
    a.loadPrevious = [vizinha] (int d) { vizinha (d, -1); };
    a.loadNext     = [vizinha] (int d) { vizinha (d, 1); };   // TRACK SEARCH >>| do CDJ-350
    a.load       = [this] (int d) { loadFromLibrary (d); };
    a.unload     = [deck] (int d) { deck (d).unload(); };
    a.resetTempo = [deck] (int d) { deck (d).resetTempo(); };
    a.reanalyse  = [deck] (int d) { deck (d).reanalyseBpm(); };
    a.reanalyseAll = [this] { reanalyseAll(); };
    a.cloneDeck  = [this, deck] (int d)
    {
        auto& other = deck (1 - d);
        (d == 0 ? deckA : deckB).cloneFrom (d == 0 ? engineB : engineA, other.tempoPercent(), d == 0 ? "B" : "A");
    };

    a.toggleHeadphoneCue = [this, deck] (int d) { return deck (d).toggleHeadphoneCue (hasPhonesOutput()); };
    a.setVolume  = [this] (int d, double v)     { return mixerPanel.setVolumeFromController (d, v * 100.0); };
    a.setTempo   = [deck] (int d, double pct)   { return deck (d).setTempoFromController (pct); };
    a.setEq      = [deck] (int d, int band, double v) { return deck (d).setEqFromController ((DeckEffects::Band) band, v); };
    a.setFilter  = [deck] (int d, double v)     { return deck (d).setFilterFromController (v); };
    a.setCrossfader = [this] (double v)         { return mixerPanel.setCrossfaderFromController (v); };
    a.setHeadMix = [this] (double v)            { headMix.store ((float) v); return headMixText (v); };

    a.jog = [eng, deck] (int d, int delta, double secondsPerTick)
    {
        auto& e = eng (d);

        // Ajuste do loop pelo jog (0.81-beta5): o giro move o inicio ou o fim do loop.
        if (deck (d).loopAdjusting())
        {
            deck (d).loopAdjustMove (delta * secondsPerTick);
            return;
        }

        if (! e.isLoaded())
            return;

        if (e.isPlaying())
        {
            // Empurra ou segura o "prato". Cada dente valia 0,15% fixo, e na FLX4 sao 720 dentes por
            // volta: um toquinho ja estourava o limite de 10%, e o DJ nao conseguia acertar fino o
            // disparo numa faixa digital. Agora a mao dele escolhe o peso, no Config.
            e.nudge (delta * 0.15 * Settings::jogSensitivityFactor());
            SlowLog::noteJog (d, delta, "tocando, sensibilidade " + juce::String (Settings::jogSensitivity() + 1) + " de 5",
                              e.jogBendPercent(), 0.0);
        }
        else if (Settings::vinylModeDeck (d))
        {
            e.scrubBy (delta * secondsPerTick);                      // vinyl mode: o som "arrasta" ate o ponto, como num CDJ
            SlowLog::noteJog (d, delta, "parado, vinyl mode", 0.0, delta * secondsPerTick);
        }
        else
        {
            e.setPosition (e.getPosition() + delta * 0.01);          // parado: so anda pela faixa
            SlowLog::noteJog (d, delta, "parado", 0.0, delta * 0.01);
        }
    };

    a.scratch = [eng, deck] (int d, int delta, double secondsPerTick)
    {
        auto& e = eng (d);

        if (deck (d).loopAdjusting())
        {
            deck (d).loopAdjustMove (delta * secondsPerTick);
            return;
        }

        if (e.isLoaded())
            e.scratchMove (delta * secondsPerTick);
    };

    a.scratchTouch = [deck] (int d, bool down) { deck (d).scratchTouch (down); };   // pelo deck: o Slip (beta5)

    a.setTrim  = [deck] (int d, double v)               { return deck (d).setTrimFromController (v); };
    a.hotCue   = [deck] (int d, int pad, bool erase)     { deck (d).hotCue (pad, erase); };
    a.beatJump = [deck] (int d, double seconds)          { deck (d).jump (seconds); };
    // Os pads tocam a pagina atual do sampler.
    // O pad do sampler: o que ele faz depende do modo (Liga e desliga, Segurar, Stutter).
    a.sampler        = [this] (int pad, bool shifted)
    {
        lastControllerSlot = sampler.slotForPad (pad);
        sampler.press (lastControllerSlot, shifted);
    };
    a.samplerRelease = [this] (int pad)               { sampler.release (sampler.slotForPad (pad)); };
    a.reloadSampler = [this]                             { return sampler.reload(); };
    a.hasSample     = [this] (int pad)                   { return sampler.hasSound (sampler.slotForPad (pad)); };
    a.samplerPadName = [this] (int pad)                  { return Sampler::slotName (sampler.slotForPad (pad)); };
    a.samplerControl = [this] (int what, int dir) -> juce::String
    {
        switch (what)
        {
            case 0:  return sampler.changePage (dir);
            case 4:  return sampler.changePage (dir);       // pads da FLX4 no Deck A
            case 5:  return Settings::samplerSixteenPads() ? sampler.changePage (dir, 1)   // Deck B com "16 pads": a pagina seguinte
                                                            : sampler.changeDeckBPage (dir); // sem: a pagina propria do Deck B
            case 1:  return sampler.nudgePitch (dir);
            case 2:  return sampler.nudgeVolume (dir);
            // CMD DV-1 (0.77): parar todos os sons, sampler no fone, volume do grupo do ultimo som tocado.
            case 6:
                for (int s = 0; s < Sampler::slots; ++s)
                    if (sampler.isPlaying (s))
                        sampler.stop (s);
                return tr (Txt::SamplerAllStopped);
            case 7:
                if (! hasPhonesOutput())
                    return tr (Txt::NoPhonesSampler);
                samplerPhonesOnly.store (! samplerPhonesOnly.load());
                return tr (samplerPhonesOnly.load() ? Txt::SamplerPhonesOnly : Txt::SamplerMasterAndPhones);
            case 8:
                return sampler.nudgeGroupVolume (Sampler::groupOf (lastControllerSlot), dir);
            default: return sampler.resetPitch();
        }
    };
    a.hasHotCue     = [eng] (int d, int pad)             { return eng (d).hasHotCue (pad); };
    a.setKey        = [deck] (int d, int s, bool speak)  { deck (d).setKey (s, speak); };
    a.shiftKey      = [deck] (int d, int dir)            { deck (d).shiftKey (dir); };
    a.loopMove      = [deck] (int d, int dir)            { deck (d).loopMove (dir); };

    a.setEffect      = [deck] (int d, int fx, bool on)   { deck (d).setEffect ((DeckEffects::Effect) fx, on); };
    a.isEffectOn     = [eng] (int d, int fx)             { return eng (d).getEffects().isOn ((DeckEffects::Effect) fx); };
    a.setEffectDepth = [eng] (int d, int fx, float v)    { eng (d).getEffects().setDepth ((DeckEffects::Effect) fx, v); };
    a.getEffectDepth = [eng] (int d, int fx)             { return eng (d).getEffects().getDepth ((DeckEffects::Effect) fx); };
    a.nudgeEchoTime  = [eng] (int d, int dir)            { return eng (d).getEffects().nudgeEchoTime (dir); };
    a.setPadFx2 = [eng] (int d, int fx, bool on)
    {
        auto& effects = eng (d).getEffects();
        const auto e = (PadFx2::Effect) fx;

        if (on && PadFx2::needsBpm (e) && ! effects.hasBeat())
            return false;

        effects.padFx2().setOn (e, on);
        return on;
    };
    a.isPadFx2On     = [eng] (int d, int fx)             { return eng (d).getEffects().padFx2().isOn ((PadFx2::Effect) fx); };
    a.setPadFx2Depth = [eng] (int d, int fx, float v)    { eng (d).getEffects().padFx2().setDepth ((PadFx2::Effect) fx, v); };
    a.padFx2ValueText = [eng] (int d, int fx)            { return eng (d).getEffects().padFx2().valueText ((PadFx2::Effect) fx); };

    a.loopIn        = [deck] (int d)                    { deck (d).loopIn(); };
    a.loopOut       = [deck] (int d)                    { deck (d).loopOut(); };
    a.reloopExit    = [deck] (int d)                    { deck (d).reloopExit(); };
    a.reloopAndStop = [deck] (int d)                    { deck (d).reloopAndStop(); };
    a.loopResize    = [deck] (int d, double factor)     { deck (d).loopResize (factor); };
    a.autoLoop      = [deck] (int d, double seconds)    { deck (d).autoLoop (seconds); };
    a.isLoopActive  = [eng] (int d)                     { return eng (d).getLoop().isActive(); };
    a.exitLoop      = [deck] (int d)                    { deck (d).exitLoop(); };
    a.toggleQuantize = []
    {
        Settings::setLoopQuantize (! Settings::loopQuantize());
        return tr (Settings::loopQuantize() ? Txt::QuantizeLigadoMesa : Txt::QuantizeDesligadoMesa);
    };
    a.crossfaderCurva = [this] (bool scratch)
    {
        Settings::setCrossfaderCurve (scratch ? 2 : 0);     // Mix = Suave, Scratch = Corte
        mixerPanel.reapplyCrossfaderCurve();
        return tr (Txt::CrossfaderCurvaMesa, tr (scratch ? Txt::CorteFaixaEntraHoraScratch : Txt::SuaveFaixasMisturamAosPoucos));
    };
    a.faderCutsModo = [this] (bool faderCuts) { mixerPanel.setCorteForcado (faderCuts); };
    a.crossfaderLigado = [this] (bool ligado)
    {
        mixerPanel.setCrossfaderDesligado (! ligado);
        return tr (ligado ? Txt::CrossfaderLigadoMesa : Txt::CrossfaderDesligadoMesa);
    };
    a.autoloopHalf  = [deck] (int d)                    { deck (d).loopResize (0.5, true); };

    a.cuePlay = [deck] (int d)                  { deck (d).cuePlay(); };
    a.seek    = [deck] (int d, double seconds)  { deck (d).seek (seconds); };
    a.bend    = [eng] (int d, double percent)   { if (eng (d).isPlaying()) eng (d).nudge (percent); };
    a.bendHold = [this, eng] (int d, int dir)
    {
        bendHeld[(size_t) juce::jlimit (0, 1, d)] = dir;

        if (dir != 0 && eng (d).isPlaying())
            eng (d).nudge (2.5 * dir);       // ja na hora; o resto vem do relogio da tela
    };
    a.setMasterVolume = [this] (double v)
    {
        masterVolume.store ((float) (v * v));     // curva parecida com a de um knob de volume
        return tr (Txt::MasterValue, juce::roundToInt (v * 100.0));
    };
    a.setPhonesVolume = [this] (double v)
    {
        phonesVolume.store ((float) (v * v));
        return tr (Txt::PhonesVolumeValue, juce::roundToInt (v * 100.0));
    };

    a.tap       = [deck] (int d)                       { deck (d).tap(); };
    a.cueRelease = [deck] (int d)                      { deck (d).cueReleased(); };
    a.search    = [eng] (int d, int delta)
    {
        // Shift + jog: busca rapida pela faixa, tocando ou parado.
        auto& e = eng (d);
        if (e.isLoaded()) e.setPosition (e.getPosition() + delta * 0.25);
    };
    a.positionText = [eng] (int d) -> juce::String
    {
        const double p = juce::jmax (0.0, eng (d).getPosition());
        const int tenths = (int) (p * 10.0);
        return juce::String (tenths / 600) + ":" + juce::String ((tenths / 10) % 60).paddedLeft ('0', 2) + "," + juce::String (tenths % 10);
    };
    a.sync      = [this, deck] (int d)
    {
        deck (1 - d).releaseSyncLockWith (d == 0 ? engineA : engineB);   // nao seguem um ao outro em roda
        deck (d).syncTo (d == 0 ? engineB : engineA, d == 0 ? "B" : "A");
    };
    a.metronome = [this, deck] (int d)                 { deck (d).toggleMetronome (hasPhonesOutput()); };
    a.smartFader = [this]                              { toggleSmartFader(); };
    a.record = [this]                                  { recordButton.onClick(); };
    a.autoCaf = [this]                                 { autoCafPlayStop(); };
    a.controllerConnected = [this]                     { checkPreferredCard(); };
    a.scaleBpm  = [deck] (int d, double f)             { deck (d).scaleBpm (f); };
    a.nudgeGrid = [deck] (int d, double ms)            { deck (d).nudgeGrid (ms); };

    // O BROWSE mexe na Biblioteca da janela, e o foco vai para ela (sem falar de novo): ao voltar
    // para o teclado, as setas continuam de onde a controladora parou.
    auto browsing = [this] (juce::String said)
    {
        const bool dialogOpen = juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;

        if (libraryPanel != nullptr && ! dialogOpen && ! libraryPanel->hasFocusInside())
            libraryPanel->focusFirst();

        return said;
    };
    a.browse      = [this, browsing] (int delta) { return browsing (library.move (delta)); };
    a.browseEnter = [this, browsing]             { return browsing (library.enter()); };
    // SELECT apertado do CDJ-350 (0.80): ele nao tem botao LOAD - cada CDJ e um deck. Numa faixa, carrega
    // no deck dele; numa pasta, entra, como o BROWSE apertado das outras mesas.
    a.browseOrLoad = [this, browsing] (int d) -> juce::String
    {
        if (library.selectedTrack() != juce::File())
        {
            loadFromLibrary (d);
            return {};
        }

        return browsing (library.enter());
    };
    a.browseUp    = [this, browsing]             { return browsing (library.switchPane()); };     // Shift + BROWSE: pastas <-> faixas
    // LEFT e RIGHT da RMX 2 (manual do VirtualDJ 8): LEFT vai para as pastas e, nelas, abre e fecha a pasta;
    // RIGHT vai para as faixas.
    a.browsePane  = [this, browsing] (int which)
    {
        if (which == 0)
            return browsing (library.pane() == LibraryBrowser::folders ? library.enter() : library.goToPane (LibraryBrowser::folders));

        return browsing (library.goToPane (LibraryBrowser::tracks));
    };
    // LOAD PREPARE da Jogvision (decisao do DJ, 16/12): a lista Prepare do Serato e, no CAF-DJ, a lista
    // Pedidos. LOAD PREPARE pede a musica; SHIFT + LOAD PREPARE abre os Pedidos no painel de faixas.
    a.requestAdd = [this]() -> juce::String
    {
        const auto f = library.selectedTrack();
        return f == juce::File() ? tr (Txt::LibChooseTrackPane) : library.addRequest (f);
    };
    a.requestShow = [this, browsing]() -> juce::String
    {
        library.setFolderIndex (0);     // Pedidos e a primeira linha das pastas
        return browsing (library.goToPane (LibraryBrowser::tracks));
    };
    a.keyLock     = [this] (int d)     { (d == 0 ? deckA : deckB).toggleKeyLock(); };
    a.isKeyLocked = [this] (int d)     { return (d == 0 ? engineA : engineB).keyLock(); };
    a.isSlipOn    = [this] (int d)     { return (d == 0 ? deckA : deckB).slipOn(); };

    a.isPlaying      = [eng] (int d) { return eng (d).isPlaying(); };
    a.isLoaded       = [eng] (int d) { return eng (d).isLoaded(); };
    a.isHeadphoneCue = [eng] (int d) { return eng (d).isHeadphoneCue(); };

    controller = std::make_unique<ControllerHub> (std::move (a));
}

void MainComponent::askToQuit (std::function<void (bool)> answer)
{
    openDialog (new ConfirmPanel (tr (Txt::QuitQuestion), std::move (answer)),
                tr (Txt::QuitQuestionTitle), this);
}

void MainComponent::showAutoCaf()
{
    juce::String title = tr (Txt::AutoCafTitle);

    if (autoCaf.isRunning())
        title = tr (Txt::AutoCafTitleOn, autoCaf.currentName());
    else if (autoCaf.created)
        title = tr (Txt::AutoCafTitleReady, autoCaf.playlist.size());

    showConfig (ConfigPanel::autoCaf, title);
}

void MainComponent::loadFromLibrary (int d)
{
    // Load A / Load B: carrega a faixa escolhida com o BROWSE. Se o cursor estiver numa pasta,
    // abre o Explorer, como antes.
    const auto track = library.selectedTrack();
    auto& panel = d == 0 ? deckA : deckB;

    // No painel de pastas: diz como chegar nas faixas (o Explorer so abre com a biblioteca vazia).
    if (track == juce::File() && library.pane() == LibraryBrowser::folders && library.folderCount() > 1)
    {
        SlowLog::noteLoad (juce::String ("Deck ") + (d == 0 ? "A" : "B") + ": LOAD sem faixa, o cursor estava nas pastas");
        announce (tr (Txt::LibChooseTrackPane));
    }
    else if (track == juce::File())
    {
        SlowLog::noteLoad (juce::String ("Deck ") + (d == 0 ? "A" : "B") + ": LOAD sem faixa na lista, abriu o Explorer");
        panel.chooseFile();
    }
    else
        panel.loadInBackground (track);
}

void MainComponent::showShowMe()
{
    // F6: as fotos da festa no telao. A janela e so o preparo; quem toca a musica continua sendo o deck.
    SlowLog::lastAction() = "abriu o Show Me";
    ShowMeWindow::open (this, this);
}

void MainComponent::showMeLoad (int deck, const juce::File& music)
{
    (deck == 1 ? deckB : deckA).loadInBackground (music, false);
}

void MainComponent::showMePlay (int deck)
{
    auto& panel = deck == 1 ? deckB : deckA;

    if (! (deck == 1 ? engineB : engineA).isPlaying())
        panel.togglePlay();
}

bool MainComponent::showMeIsPlaying (int deck)
{
    return (deck == 1 ? engineB : engineA).isPlaying();
}

void MainComponent::showMeStarted (std::unique_ptr<ShowMeScreen> exibicao)
{
    // A janela de preparo fecha e o programa fica com a exibicao, que e uma janela a parte: com as
    // fotos no ar o DJ continua com o CAF-DJ inteiro, e o Alt+Tab leva e traz entre os dois.
    showMe = std::move (exibicao);

    if (showMe == nullptr)
        return;

    juce::Component::SafePointer<MainComponent> safe (this);
    showMe->onFinish = [safe]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr)
                return;

            safe->showMe.reset();
            SlowLog::lastAction() = "terminou o Show Me";
            SlowLog::noteEvent ("Show Me terminou");

            if (auto* w = safe->getTopLevelComponent())
                w->toFront (true);

            safe->deckA.focusFirstControl();
        });
    };
}

void MainComponent::showMePauseMusic (int deck, bool pausar)
{
    auto& panel = deck == 1 ? deckB : deckA;

    if ((deck == 1 ? engineB : engineA).isPlaying() == pausar)
        panel.togglePlay();
}

bool MainComponent::showMeLoaded (int deck, const juce::File& music)
{
    const auto& engine = deck == 1 ? engineB : engineA;
    return engine.isLoaded() && engine.getFile() == music;
}

bool MainComponent::showMeTrackEnded (int deck)
{
    // Acabou sozinha, e nao foi o DJ que pausou: a agulha esta no fim do arquivo.
    const auto& engine = deck == 1 ? engineB : engineA;
    return engine.isLoaded() && ! engine.isPlaying() && engine.getRemaining() < 0.5;
}

void MainComponent::showMeFadeOut (int deck, double seconds)
{
    // Numa retrospectiva a trilha foi montada para aquelas fotos: a musica desce para acabar junto
    // com a ultima, e o deck fica pausado no volume de antes, pronto para a proxima faixa.
    fadeDeck = juce::jlimit (0, 1, deck);
    fadeKeep = mixerPanel.volumeValue (fadeDeck);
    fadeFrom = fadeKeep;
    fadeTo = 0.0;
    fadeStartMs = (double) Watchdog::now();
    fadeEndMs = fadeStartMs + juce::jmax (0.5, seconds) * 1000.0;
    fadeLastSet = fadeFrom;
    fadeStops = true;
}

void MainComponent::showMeFadeCancel (int deck)
{
    if (fadeDeck != juce::jlimit (0, 1, deck) || fadeKeep < 0.0)
        return;

    // O DJ voltou fotos: a musica sobe de volta ao volume dele, sem pulo.
    fadeFrom = mixerPanel.volumeValue (fadeDeck);
    fadeTo = fadeKeep;
    fadeStartMs = (double) Watchdog::now();
    fadeEndMs = fadeStartMs + 1500.0;
    fadeLastSet = fadeFrom;
    fadeStops = false;
    announce (tr (Txt::ShowMeMusicBack), false);
}

void MainComponent::updateShowMeFade()
{
    if (fadeDeck < 0)
        return;

    // Mao do DJ no volume durante a descida: ele manda, a descida acaba aqui.
    if (fadeLastSet >= 0.0 && std::abs (mixerPanel.volumeValue (fadeDeck) - fadeLastSet) > 0.5)
    {
        fadeDeck = -1;
        fadeKeep = -1.0;
        return;
    }

    const double now = (double) Watchdog::now();
    const double t = juce::jlimit (0.0, 1.0, (now - fadeStartMs) / juce::jmax (1.0, fadeEndMs - fadeStartMs));
    const double valor = fadeFrom + (fadeTo - fadeFrom) * t;
    mixerPanel.setVolumeFromController (fadeDeck, valor);
    fadeLastSet = mixerPanel.volumeValue (fadeDeck);

    if (t < 1.0)
        return;

    if (fadeStops)
    {
        auto& panel = fadeDeck == 0 ? deckA : deckB;

        if ((fadeDeck == 0 ? engineA : engineB).isPlaying())
            panel.togglePlay();

        mixerPanel.setVolumeFromController (fadeDeck, fadeKeep);   // o volume do DJ fica como estava
    }

    fadeDeck = -1;
    fadeKeep = -1.0;
    fadeLastSet = -1.0;
}

bool MainComponent::showMeKey (const juce::KeyPress& key)
{
    // Com as fotos no ar, as teclas que o exibidor nao usa continuam valendo no CAF-DJ: o DJ
    // segue mixando de teclado sem sair da exibicao.
    return keyPressed (key);
}

void MainComponent::showLibrary()
{
    // F5: o foco vai para a Biblioteca, que fica na janela (entre a Ajuda e o Config).
    const SlowLog::Scope slow ("abrir a Biblioteca");
    SlowLog::lastAction() = "abriu a Biblioteca";
    libraryPanel->focusFirst();

    // "Biblioteca. Pastas. Electronic, aberta" ou "Biblioteca. Faixas. Ice MC - Think About the Way"
    announce (tr (Txt::LibraryTitle, tr (library.pane() == LibraryBrowser::folders ? Txt::LibFoldersTitle : Txt::LibTracksTitle),
                  library.describeCurrent()), false);
}

void MainComponent::showConfig (int section, const juce::String& extra)
{
    const SlowLog::Scope slow ("abrir o Config");
    SlowLog::lastAction() = "abriu o Config";
    // Primeira vez no Auto-CAF (lista vazia): o Explorer abre sozinho para escolher as faixas.
    const bool openExplorer = autoCaf.playlist.isEmpty() && ! autoCaf.created;

    // Lista nova: a caixa Aleatorio comeca como esta nas Opcoes do Auto-CAF.
    if (! autoCaf.created && ! autoCaf.isRunning())
        autoCaf.shuffle = Settings::autoCafShuffle();

    auto* panel = new ConfigPanel (deviceManager, settingsFile(), autoCaf, openExplorer, (ConfigPanel::Section) section);
    juce::String title;

    if (section == ConfigPanel::library)
        title = tr (Txt::ConfigTitleMenu, panel->describeSection (0));
    else
        title = tr (Txt::ConfigTitleSection, panel->describeSection (section), extra);

    // Esc ou Alt+F4: desfaz o que mudou desde que abriu (decisao do DJ, 12/12); o Aplicar guarda.
    juce::Component::SafePointer<ConfigPanel> seguro (panel);
    openDialog (panel, title, this, [seguro]
    {
        if (seguro == nullptr)
            return;

        if (! seguro->desistir().isEmpty())
            Queda::depois (500, "Config: fala desfeito", [] { announce (tr (Txt::ConfigDesfeito), false); });
    });
}

void MainComponent::showAudioSettings()
{
    // Ao abrir, fala o resumo: driver, placa, taxa, buffer e quantas saidas a placa tem.
    showConfig (ConfigPanel::audio, AudioSettingsPanel::describe (deviceManager));
}

juce::File MainComponent::settingsFile()
{
    return Settings::dataFolder().getChildFile ("audio.xml");
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void MainComponent::resized()
{
    // Tela nova (fase 1 do mouse, beta2), pensada para 1366 por 768 (Config, Avancado, Interface
    // aumenta tudo em telas maiores). De cima para baixo: barra com os botoes, as duas ondas
    // empilhadas, os decks com o mixer no meio, e a biblioteca na parte de baixo.
    // A ordem do Tab nao mudou: Deck A, Mixer, Deck B, Ajuda, Biblioteca, Config.
    auto area = getLocalBounds().reduced (6);

    auto barra = area.removeFromTop (34);
    configButton.setBounds (barra.removeFromRight (100).reduced (2));
    helpButton.setBounds (barra.removeFromRight (100).reduced (2));
    recordButton.setBounds (barra.removeFromRight (110).reduced (2));
    showMeButton.setBounds (barra.removeFromRight (110).reduced (2));
    barra.removeFromRight (16);         // espaco entre os grupos (0.75-beta5)
    smartFaderButton.setBounds (barra.removeFromRight (114).reduced (2));
    autoCafButton.setBounds (barra.removeFromRight (114).reduced (2));
    tituloDaTela.setBounds (barra.withTrimmedRight (8));     // "CAF-DJ", ou com o aviso da tela leve
    area.removeFromTop (4);

    // As ondas: a altura cresce um pouco em telas altas, sem roubar a biblioteca.
    auto ondas = area.removeFromTop (juce::jlimit (64, 110, area.getHeight() / 9));
    deckA.gradeDoAlto().setBounds (ondas.removeFromTop (ondas.getHeight() / 2).reduced (0, 1));
    deckB.gradeDoAlto().setBounds (ondas.reduced (0, 1));
    area.removeFromTop (4);

    // 0.75: um pouco mais alto, para os hot cues e os loops no pe dos decks (fase 2 da tela).
    auto meio = area.removeFromTop (juce::jmax (382, juce::roundToInt (area.getHeight() * 0.64)));
    const int mixerWidth = juce::jlimit (280, 340, meio.getWidth() / 4);
    const int deckWidth = (meio.getWidth() - mixerWidth - 8) / 2;
    deckA.setBounds (meio.removeFromLeft (deckWidth));
    deckB.setBounds (meio.removeFromRight (deckWidth));
    mixerPanel.setBounds (meio.reduced (4, 0));
    area.removeFromTop (4);

    if (libraryPanel != nullptr)
    {
        libraryPanel->reservaNoTopo (juce::jlimit (0, 720, area.getWidth() - 520));
        libraryPanel->setBounds (area);
        posicionaSamplerNaTela();
    }
}

void MainComponent::posicionaSamplerNaTela()
{
    // Os pads do sampler na ponta direita da linha de cima da Biblioteca (fase 2, 0.75). Com a busca
    // aberta, a linha e do campo de busca: os pads somem.
    if (samplerNaTela == nullptr || libraryPanel == nullptr)
        return;

    const auto r = libraryPanel->areaReservada();
    samplerNaTela->setVisible (! r.isEmpty());
    samplerNaTela->setBounds (r + libraryPanel->getPosition());
}

void MainComponent::desenharPeloProcessador()
{
    auto& desk = juce::Desktop::getInstance();

    for (int i = 0; i < desk.getNumComponents(); ++i)
        if (auto* peer = desk.getComponent (i)->getPeer())
        {
            const int qual = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");

            if (qual >= 0 && peer->getCurrentRenderingEngine() != qual)
                peer->setCurrentRenderingEngine (qual);
        }
}

void MainComponent::conferirDesenhoDaTela()
{
    // Tela leve: com leitor de tela, as animacoes param (decisao do DJ, 01/12: automatico, sem opcao).
    const bool leve = platform::screenReaderRunning();

    if (leve != TelaMouse::telaLeve().load() || ! telaLeveAnotada)
    {
        TelaMouse::telaLeve().store (leve);

        if (telaLeveAnotada || leve)
            SlowLog::noteEvent (leve ? "tela leve: leitor de tela ligado, animacoes paradas"
                                     : "tela completa: leitor de tela desligado");

        telaLeveAnotada = true;
        // Para quem enxerga ao lado entender por que as ondas pararam.
        tituloDaTela.setText (leve ? juce::String ("CAF-DJ") + juce::String::fromUTF8 (" \xc2\xb7 ") + tr (Txt::TelaLeve)
                                   : juce::String ("CAF-DJ"), juce::dontSendNotification);
    }

    // Plano B: uma tela parada dentro da placa de video e o CAF-DJ passa a desenhar pelo processador,
    // desta vez e das proximas (a escolha fica guardada e anotada). Eram duas; com o driver Intel da
    // Inpulse 500 cada uma custava uns 5 s logo depois do LOAD (decisao do DJ, 18/12, 0.81-beta6:
    // sem lista de drivers, a primeira travada ja basta).
    if (! Settings::drawWithCpu() && Watchdog::paradasNaPlaca.load() >= 1)
    {
        Settings::setDrawWithCpu (true);
        SlowLog::noteEvent ("a placa de video travou a janela " + juce::String (Watchdog::paradasNaPlaca.load())
                            + " vezes: a tela passa a ser desenhada pelo processador");
        SlowLog::write ("desenho da tela passou para o processador (a placa de video travou a janela)", 0.0);
    }

    // Vale tambem para as janelas abertas depois (Config, Biblioteca, Show Me).
    if (Settings::drawWithCpu())
        desenharPeloProcessador();
}

juce::String MainComponent::retratoDoComputador() const
{
    using S = juce::SystemStats;
    juce::String s;
    s << S::getCpuModel().trim() << " (" << S::getNumPhysicalCpus() << " nucleos), "
      << juce::String (S::getMemorySizeInMegabytes() / 1024.0, 1).replaceCharacter ('.', ',') << " GB de memoria, "
      << S::getOperatingSystemName();

    const auto placa = juce::String (platform::videoAdapter().c_str());

    if (placa.isNotEmpty())
        s << ", placa de video " << placa;

    // O disco do Windows e o das musicas: SSD ou HD (o que mais pesa na Biblioteca e nos hot cues).
    auto disco = [] (const juce::File& f) -> juce::String
    {
        const int ssd = platform::diskIsSsd (f.getFullPathName().toWideCharPointer());
        return ssd == 1 ? "SSD" : ssd == 0 ? "HD" : "?";
    };

   #if JUCE_WINDOWS
    const auto windows = juce::File::getSpecialLocation (juce::File::windowsSystemDirectory);
    s << ", disco do Windows " << windows.getFullPathName().substring (0, 2) << " " << disco (windows);
   #endif

    const auto musicas = Settings::musicFolder();

    if (musicas.getFullPathName().isNotEmpty())
        s << ", disco das musicas " << musicas.getFullPathName().substring (0, 2) << " " << disco (musicas);

    if (Settings::drawWithCpu())
        s << ", tela desenhada pelo processador";

    return s;
}

void MainComponent::atualizaBarraDeCima()
{
    const bool gravando = recorder.getState() != Recorder::State::idle;

    if (recordButton.getToggleState() != gravando)
    {
        recordButton.setToggleState (gravando, juce::dontSendNotification);
        recordButton.setButtonText (tr (gravando ? Txt::MouseRecording : Txt::MouseRecord));
    }

    // Fase 4 (0.75-beta5): Auto-CAF tocando e Smart Fader ligado ficam acesos.
    const bool autoCafTocando = autoCaf.isRunning();

    if (autoCafButton.getToggleState() != autoCafTocando)
    {
        autoCafButton.setToggleState (autoCafTocando, juce::dontSendNotification);
        autoCafButton.setButtonText (tr (autoCafTocando ? Txt::MouseAutoCafStop : Txt::MouseAutoCafPlay));
    }

    if (smartFaderButton.getToggleState() != smartFader)
        smartFaderButton.setToggleState (smartFader, juce::dontSendNotification);
}
//==============================================================================
// Smart Fader
//==============================================================================
void MainComponent::toggleSmartFader()
{
    smartFader = ! smartFader;
    const double t = (mixerPanel.getCrossfader() + 1.0) * 0.5;
    smartPassage.reset (t);     // nada guardado de antes (decisao do DJ, 07/12)
    SlowLog::noteSmartFader (smartFader ? "ligado" : "desligado");
    juce::String s = tr (smartFader ? Txt::SmartFaderOn : Txt::SmartFaderOff);

    if (smartFader && (! engineA.getBeats().known() || ! engineB.getBeats().known()))
        s << tr (Txt::SmartFaderNeedsBpm);

    announce (s);
}

void MainComponent::smartFaderFollow (double t)
{
    if (! smartFader)
        return;

    auto info = [] (const DeckEngine& e)
    {
        SmartFader::Passage::Deck d;

        if (e.isLoaded() && e.getBeats().known())
        {
            d.file = e.getFile().getFullPathName();
            d.gridBpm = e.getBeats().bpm;
            d.currentBpm = e.currentBpm();
        }

        return d;
    };

    double pctA = 0.0, pctB = 0.0;
    const auto r = smartPassage.follow (t, info (engineA), info (engineB), pctA, pctB);
    using R = SmartFader::Passage::Result;

    if (r == R::cancelled)
    {
        SlowLog::noteSmartFader ("passagem cancelada: faixa ou grid mudou num deck; o andamento ficou onde estava");
        return;
    }

    if (r != R::started && r != R::apply && r != R::finished)
        return;

    deckA.setTempoDirect (pctA);
    deckB.setTempoDirect (pctB);

    auto bpm = [] (double v) { return juce::String (v, 2); };

    // No comeco de cada passagem o NVDA fala so "Smart Fader": quem ouve sabe que ele esta ligado (decisao do
    // DJ, 07/12, depois de esquecer o Smart Fader ligado desde a manha - a luz da FLX4 nao serve a quem e cego).
    if (r == R::started)
        announce (tr (Txt::SmartFaderPassage));

    if (r == R::started)
        SlowLog::noteSmartFader (juce::String ("passagem do Deck ") + (smartPassage.fromDeck() == 0 ? "A" : "B")
                                 + ", de " + bpm (smartPassage.startBpm()) + " a " + bpm (smartPassage.endBpm()) + " BPM");
    else if (r == R::finished)
        SlowLog::noteSmartFader ("passagem terminou: Deck A em " + juce::String (pctA, 2) + "%, Deck B em "
                                 + juce::String (pctB, 2) + "%");
}

void MainComponent::reanalyseAll()
{
    const bool a = engineA.isLoaded(), b = engineB.isLoaded();

    if (! a && ! b)
    {
        announce (tr (Txt::NoTrackAnywhere));
        return;
    }

    if (a && b)
        announce (tr (Txt::AnalysingBoth));

    // Cada deck fala o seu resultado quando terminar.
    if (a) deckA.reanalyseBpm (false, ! b);
    if (b) deckB.reanalyseBpm (false, ! a);
}

juce::String MainComponent::peakCause (int d) const
{
    const auto& pm = peakMoment[d];
    const float eq[3] = { pm.eqDb[0].load(), pm.eqDb[1].load(), pm.eqDb[2].load() };
    return describePeak (deckPeak[d].load(), pm.atMs.load(), pm.effects.load(), eq, pm.filter.load(),
                         pm.backspin.load(), pm.scrubbing.load(), pm.looping.load(), pm.extra.load());
}

juce::String MainComponent::describePeak (float peak, juce::int64 atMs, int effects, const float* eqDb, float filter,
                                          bool backspin, bool scrubbing, bool looping, int extra)
{
    // So para picos acima de 150%: "O pico de 963% foi as 08:40:12, com Eco ligado e grave em +6 dB."
    if (atMs == 0 || peak <= 1.5f)
        return {};

    juce::StringArray what;

    for (int i = 0; i < DeckEffects::numEffects; ++i)
        if ((effects & (1 << i)) != 0)
            what.add (tr (Txt::PeakEffectOn, DeckEffects::nameOf ((DeckEffects::Effect) i)));

    const Txt bands[3] = { Txt::BandHigh, Txt::BandMid, Txt::BandLow };

    for (int b = 0; b < 3; ++b)
        if (eqDb[b] > 0.5f)
            what.add (tr (Txt::PeakEqUp, tr (bands[b]).toLowerCase(), juce::roundToInt (eqDb[b])));

    if (std::abs (filter) > 0.02f)
        what.add (tr (Txt::PeakFilter, juce::roundToInt (filter * 100.0f)));

    if (backspin)   what.add (tr (Txt::PeakBackspin));
    if (scrubbing)  what.add (tr (Txt::PeakScrubbing));
    if (looping)    what.add (tr (Txt::PeakLoop));
    if ((extra & 1) != 0)   what.add (tr (Txt::PeakBrake));
    if ((extra & 2) != 0)   what.add (tr (Txt::PeakEchoTail));
    if ((extra & 4) != 0)   what.add (tr (Txt::PeakDeckStopped));

    const auto when = juce::Time (atMs).formatted ("%H:%M:%S");
    const int percent = juce::roundToInt (peak * 100.0f);

    if (what.isEmpty())
        return tr (Txt::PeakFileLoud, percent, when);

    const auto list = what.size() == 1 ? what[0]
                                       : tr (Txt::TimeAnd, what.joinIntoString (", ", 0, what.size() - 1), what[what.size() - 1]);
    return tr (Txt::PeakWith, percent, when, list);
}

//==============================================================================
namespace
{
    juce::String duracaoFalada (double segundos)
    {
        const int total = juce::roundToInt (segundos);
        return total < 60 ? tr (Txt::StemsSegundos, total) : tr (Txt::StemsMinutos, total / 60, total % 60);
    }

    juce::String duracaoCurta (double segundos)
    {
        const int total = juce::roundToInt (segundos);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }
}

void MainComponent::testarStems (int deck)
{
    // A fila (etapa 1) esta preparando uma faixa: as duas separacoes juntas nao cabem na memoria.
    if (filaStems.rodando() && ! stems.rodando())
    {
        announce (tr (Txt::StemsFilaOcupada));
        return;
    }

    // Apertar de novo para o teste. A janela nao espera: o aviso de "parado" vem quando ele parar.
    if (stems.rodando())
    {
        stems.parar (0);
        announce (tr (Txt::StemsParado));
        return;
    }

    const auto letra = juce::String (deck == 0 ? "A" : "B");
    auto& engine = deck == 0 ? engineA : engineB;
    const auto faixa = engine.getFile();

    if (! engine.isLoaded() || ! faixa.existsAsFile())
    {
        announce (tr (Txt::StemsSemFaixa, letra));
        return;
    }

    // CAFDJ_STEMS_MODELO: outro arquivo de modelo (testes automaticos, com um modelo vazio).
    auto modelo = Stems::modelFile();
    const auto outro = juce::SystemStats::getEnvironmentVariable ("CAFDJ_STEMS_MODELO", {});

    if (outro.isNotEmpty())
        modelo = juce::File (outro);
    else if (! Stems::modelLooksReal (modelo))
    {
        announce (tr (Txt::StemsSemModelo));
        SlowLog::noteEvent ("stems (teste): modelo nao encontrado em " + modelo.getFullPathName());
        return;
    }

    const auto pasta = Settings::recordFolder().getChildFile ("Stems");
    stemsFalado = 0;

    if (! stems.comecar (faixa, pasta, modelo))
        return;

    SlowLog::lastAction() = "teste de stems no Deck " + letra;
    SlowLog::noteEvent ("stems (teste) comecou: Deck " + letra + ", " + faixa.getFileName() + ", "
                        + juce::String (Stems::Separador::processosPadrao()) + " ao mesmo tempo");
    announce (tr (Txt::StemsComecou, faixa.getFileNameWithoutExtension()));
}

void MainComponent::stemsTerminou (const Stems::Resultado& r)
{
    // Para a configuracao minima: o tempo, a faixa e quantos ao mesmo tempo, ao lado do retrato do
    // computador que os Eventos ja guardam ao abrir.
    const auto sobre = r.faixa.getFileName() + " (" + duracaoCurta (r.segundosMusica) + ")";

    if (r.ok)
    {
        SlowLog::noteEvent ("stems (teste) prontos: " + sobre + " em " + duracaoCurta (r.segundosLevou)
                            + " (modelo " + juce::String (r.segundosModelo, 1) + " s), "
                            + juce::String (r.processos) + " ao mesmo tempo, "
                            + juce::String (r.segundosLevou / juce::jmax (1.0, r.segundosMusica), 2) + " vezes a duracao da faixa");
        announce (tr (Txt::StemsPronto, duracaoFalada (r.segundosLevou), duracaoFalada (r.segundosMusica)));
    }
    else if (r.parado)
    {
        SlowLog::noteEvent ("stems (teste) parado: " + sobre + " depois de " + duracaoCurta (r.segundosLevou)
                            + ", em " + juce::String (juce::roundToInt (stems.progresso() * 100.0f)) + "%");
    }
    else
    {
        SlowLog::noteEvent ("stems (teste) falhou: " + sobre + ": " + r.erro);
        announce (tr (Txt::StemsErro, r.erro));
    }

    // A fila esperava o teste terminar.
    stems.esperaSair();
    filaStems.retomar();
}

void MainComponent::pedirStems (int deck)
{
    auto& engine = deck == 0 ? engineA : engineB;

    if (! engine.isLoaded())
    {
        announce (tr (Txt::StemsSemFaixa, deck == 0 ? "A" : "B"));
        return;
    }

    SlowLog::lastAction() = juce::String ("pediu stems no Deck ") + (deck == 0 ? "A" : "B");
    const auto fala = filaStems.pedir (engine.getFile());

    if (fala.isNotEmpty())
        announce (fala);
}

void MainComponent::oferecerStems (int deck)
{
    // Config, Avancado, "Stems": Oferecer para preparar (decisao do DJ, 02/12: falar e esperar a
    // tecla, sem janela). Nada se a faixa ja tem stems, ja esta na fila, e um stem, ou sem modelo.
    if (Settings::stemsOffer() != 0)
        return;

    auto& engine = deck == 0 ? engineA : engineB;
    const auto f = engine.getFile();

    if (! engine.isLoaded() || Stems::Guardados::ehStem (f) || Stems::Guardados::tem (f)
         || filaStems.estado (f).isNotEmpty() || Stems::Fila::modeloParaUsar() == juce::File())
        return;

    announce (tr (Txt::StemsOferta, deck == 0 ? "Ctrl+Shift+S" : "Alt+Shift+S"), false);
}

void MainComponent::guardaFilaStems()
{
    const auto arq = Stems::Guardados::arquivoDaFila();

    if (! Settings::stemsKeepQueue())
    {
        filaGuardada.clear();
        arq.deleteFile();
        return;
    }

    juce::StringArray linhas;

    for (auto& f : filaStems.esperando())
        linhas.add (f.getFullPathName());

    const auto texto = linhas.joinIntoString ("\r\n");

    if (texto == filaGuardada && arq.existsAsFile() == linhas.size() > 0)
        return;

    filaGuardada = texto;

    if (linhas.isEmpty())
        arq.deleteFile();
    else
    {
        arq.getParentDirectory().createDirectory();
        arq.replaceWithText (texto + "\r\n", false, false, "\r\n");
    }
}

juce::String MainComponent::apagaStems (const juce::File& faixa)
{
    if (! Stems::Guardados::tem (faixa) && Stems::Guardados::voz (faixa) == juce::File())
        return tr (Txt::StemsApagarNaoTem);

    if (! Stems::Guardados::apaga (faixa))
        return tr (Txt::StemsApagarFalhou);

    // O deck que toca esta faixa volta para a original na hora.
    for (auto* engine : { &engineA, &engineB })
        if (engine->isLoaded() && engine->getFile() == faixa)
            engine->desligaStems();

    SlowLog::noteEvent ("stems apagados: " + faixa.getFileName());
    library.stemsChanged();
    atualizaStemsDosDecks();
    return tr (Txt::StemsApagados, faixa.getFileNameWithoutExtension());
}

void MainComponent::atualizaStemsDosDecks()
{
    // Modo "EQ atua como: Stems" (Guia Stems): a faixa com stems prontos carrega a voz e o
    // instrumental na memoria; a que esta na fila deixa o EQ sem efeito ate ficar pronta.
    const bool modo = Stems::modoStems().load();

    for (int d = 0; d < 2; ++d)
    {
        auto* engine = d == 0 ? &engineA : &engineB;
        auto& painel = d == 0 ? deckA : deckB;

        if (! engine->isLoaded())
        {
            painel.setEtiquetaStems ({});
            continue;
        }

        const auto f = engine->getFile();
        const bool naFila = filaStems.estado (f).isNotEmpty();
        engine->setStemsPreparando (modo && naFila);
        const bool tem = Stems::Guardados::tem (f);

        if (modo && ! engine->stemsCarregando() && tem)
        {
            engine->carregaStems (Stems::Guardados::voz (f), Stems::Guardados::instrumental (f));
            SlowLog::noteEvent ("stems no deck: " + f.getFileName());
        }

        // A etiqueta do deck (beta7, so desenho).
        juce::String etiqueta;

        if (tem)
            etiqueta = modo && engine->stemsProntos() ? tr (Txt::StemsTagEq) : tr (Txt::StemsTagProntos);
        else if (naFila && filaStems.atual() == f && filaStems.rodando())
            etiqueta = tr (Txt::StemsTagPreparando, juce::roundToInt (filaStems.progresso() * 100.0f));
        else if (naFila)
            etiqueta = tr (Txt::StemsTagFila);

        painel.setEtiquetaStems (etiqueta);
    }
}
}
